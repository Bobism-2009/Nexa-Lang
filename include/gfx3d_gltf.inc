// gfx3d.gltf and its animation: glTF 2.0 models, skinned and animated.
//
//   gfx3d.gltf(path)               a .glb or .gltf file as a model handle. The
//                                  handle is a model like gfx3d.model's: draw,
//                                  model_tris and gfx3d.use work on it the same.
//   gfx3d.model_texture(id)        the texture the file carries (the first
//                                  material's base colour), loaded with it, as
//                                  a handle for gfx3d.use; 0 when it has none.
//   gfx3d.clips(id)                how many animations the file has.
//   gfx3d.clip(id, name)           the index of the animation with that name,
//                                  or -1.
//   gfx3d.clip_length(id, clip)    its length in seconds.
//   gfx3d.pose(id, clip, t)        put the model in that animation's pose at t
//                                  seconds; clip -1 is the rest pose.
//   gfx3d.pose(id, clip, t, clip2, t2, w)
//                                  the same, blended toward a second animation
//                                  by w (0 is all the first, 1 all the second):
//                                  a walk easing into a run, an idle into an
//                                  attack.
//
// What is read: every mesh in the file's scene, with its node transforms;
// triangles (lists, strips and fans; points and lines are left out);
// positions, normals, the first set of texture coordinates, and the first set
// of joints and weights; skins; animations of translation, rotation and scale,
// with LINEAR, STEP and CUBICSPLINE interpolation; a .glb's own buffer, and a
// .gltf's buffers from base64 data: URIs or from files beside it. Images come
// from a buffer view or a URI the same way, decoded as gfx3d.texture decodes.
// Not read: morph targets, sparse accessors (the file is refused rather than
// drawn wrong), cameras, lights, and any material beyond the first texture.
//
// Skinning is done on the CPU, at gfx3d.pose: the corners are moved by their
// joints and the model's mesh is sent to the GPU again at its next draw. The
// pose belongs to the handle, so drawing two characters in different poses
// from one file means pose, draw, pose, draw.
//
// gfx3d.draw sizes a model by its longest side. For a glTF model that is the
// rest pose's, so an animation moves the model within its usual size rather
// than rescaling it every frame as its arms swing out.
//
// A program that never calls any of these carries none of it: the slice is
// appended after the model and texture code, and the two hooks it needs in
// them -- the mesh's corners going to the GPU again after a pose, and a
// texture decoded from memory -- are spliced in by text only then.
inline std::string gfx3dGltfCpp() {
    return R"NEXA_GLTF(
// --- gfx3d.gltf ----------------------------------------------------------------

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace __nexa_gltf {

// --- JSON: only what a glTF file holds -------------------------------------------
struct J {
    enum T { NUL, BOOL, NUM, STR, ARR, OBJ };
    T t = NUL;
    double n = 0.0;
    bool b = false;
    std::string s;
    std::vector<J> a;                // the array's items, or the object's values
    std::vector<std::string> keys;   // the object's keys, one per value
    const J* get(const char* k) const {
        if (t != OBJ) return nullptr;
        for (size_t i = 0; i < keys.size(); i++) if (keys[i] == k) return &a[i];
        return nullptr;
    }
    size_t size() const { return t == ARR ? a.size() : 0; }
    const J* at(size_t i) const { return (t == ARR && i < a.size()) ? &a[i] : nullptr; }
    double num(const char* k, double d) const {
        const J* v = get(k);
        return (v && v->t == NUM) ? v->n : d;
    }
    int idx(const char* k) const {
        const J* v = get(k);
        return (v && v->t == NUM && v->n >= 0.0 && v->n < 2147483647.0) ? (int)v->n : -1;
    }
    std::string str(const char* k) const {
        const J* v = get(k);
        return (v && v->t == STR) ? v->s : std::string();
    }
};

struct P {
    const char* s;
    const char* e;
    int depth;
};

static void ws(P& p) {
    while (p.s < p.e && (*p.s == ' ' || *p.s == '\n' || *p.s == '\r' || *p.s == '\t')) p.s++;
}

static void utf8(std::string& out, unsigned c) {
    if (c < 0x80) out += (char)c;
    else if (c < 0x800) { out += (char)(0xC0 | (c >> 6)); out += (char)(0x80 | (c & 0x3F)); }
    else if (c < 0x10000) {
        out += (char)(0xE0 | (c >> 12)); out += (char)(0x80 | ((c >> 6) & 0x3F)); out += (char)(0x80 | (c & 0x3F));
    } else {
        out += (char)(0xF0 | (c >> 18)); out += (char)(0x80 | ((c >> 12) & 0x3F));
        out += (char)(0x80 | ((c >> 6) & 0x3F)); out += (char)(0x80 | (c & 0x3F));
    }
}

static int hex4(P& p, unsigned* v) {
    if (p.e - p.s < 4) return 0;
    unsigned x = 0;
    for (int i = 0; i < 4; i++) {
        const char c = *p.s++;
        x <<= 4;
        if (c >= '0' && c <= '9') x |= (unsigned)(c - '0');
        else if (c >= 'a' && c <= 'f') x |= (unsigned)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') x |= (unsigned)(c - 'A' + 10);
        else return 0;
    }
    *v = x;
    return 1;
}

static int str(P& p, std::string& out) {
    p.s++;  // the opening quote
    while (p.s < p.e && *p.s != '"') {
        const char c = *p.s++;
        if (c != '\\') { out += c; continue; }
        if (p.s >= p.e) return 0;
        const char x = *p.s++;
        switch (x) {
            case 'n': out += '\n'; break;
            case 't': out += '\t'; break;
            case 'r': out += '\r'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'u': {
                unsigned c1 = 0;
                if (!hex4(p, &c1)) return 0;
                // A surrogate pair is one character written as two.
                if (c1 >= 0xD800 && c1 < 0xDC00 && p.e - p.s >= 6 && p.s[0] == '\\' && p.s[1] == 'u') {
                    p.s += 2;
                    unsigned c2 = 0;
                    if (!hex4(p, &c2)) return 0;
                    c1 = 0x10000 + ((c1 - 0xD800) << 10) + (c2 - 0xDC00);
                }
                utf8(out, c1);
                break;
            }
            default: out += x; break;
        }
    }
    if (p.s >= p.e) return 0;
    p.s++;
    return 1;
}

static int val(P& p, J& v) {
    // A file nested this deep is not a glTF file; refusing it keeps a hostile
    // one from running the stack out.
    if (++p.depth > 64) return 0;
    ws(p);
    if (p.s >= p.e) return 0;
    const char c = *p.s;
    int ok = 1;
    if (c == '{' || c == '[') {
        const bool obj = (c == '{');
        const char close = obj ? '}' : ']';
        v.t = obj ? J::OBJ : J::ARR;
        p.s++;
        ws(p);
        if (p.s < p.e && *p.s == close) {
            p.s++;
        } else {
            for (;;) {
                ws(p);
                if (obj) {
                    std::string k;
                    if (p.s >= p.e || *p.s != '"' || !str(p, k)) { ok = 0; break; }
                    ws(p);
                    if (p.s >= p.e || *p.s != ':') { ok = 0; break; }
                    p.s++;
                    v.keys.push_back(k);
                }
                v.a.emplace_back();
                if (!val(p, v.a.back())) { ok = 0; break; }
                ws(p);
                if (p.s < p.e && *p.s == ',') { p.s++; continue; }
                if (p.s < p.e && *p.s == close) { p.s++; break; }
                ok = 0;
                break;
            }
        }
    } else if (c == '"') {
        v.t = J::STR;
        ok = str(p, v.s);
    } else if (p.e - p.s >= 4 && std::memcmp(p.s, "true", 4) == 0) {
        v.t = J::BOOL; v.b = true; p.s += 4;
    } else if (p.e - p.s >= 5 && std::memcmp(p.s, "false", 5) == 0) {
        v.t = J::BOOL; v.b = false; p.s += 5;
    } else if (p.e - p.s >= 4 && std::memcmp(p.s, "null", 4) == 0) {
        p.s += 4;
    } else {
        // The text is held in a std::string, so strtod stops at its end.
        char* end = nullptr;
        v.t = J::NUM;
        v.n = std::strtod(p.s, &end);
        if (!end || end == p.s || end > p.e) ok = 0;
        else p.s = end;
    }
    p.depth--;
    return ok;
}

// --- maths: column-major 4x4, as the rest of gfx3d keeps them --------------------
static void ident(float* m) {
    for (int i = 0; i < 16; i++) m[i] = (i % 5 == 0) ? 1.0f : 0.0f;
}

static void mul(float* out, const float* a, const float* b) {
    float r[16];
    for (int c = 0; c < 4; c++)
        for (int k = 0; k < 4; k++)
            r[c * 4 + k] = a[k] * b[c * 4] + a[4 + k] * b[c * 4 + 1] + a[8 + k] * b[c * 4 + 2] + a[12 + k] * b[c * 4 + 3];
    std::memcpy(out, r, sizeof(r));
}

static void trs(float* m, const float* t, const float* q, const float* s) {
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    m[0] = (1.0f - 2.0f * (y * y + z * z)) * s[0];
    m[1] = (2.0f * (x * y + z * w)) * s[0];
    m[2] = (2.0f * (x * z - y * w)) * s[0];
    m[3] = 0.0f;
    m[4] = (2.0f * (x * y - z * w)) * s[1];
    m[5] = (1.0f - 2.0f * (x * x + z * z)) * s[1];
    m[6] = (2.0f * (y * z + x * w)) * s[1];
    m[7] = 0.0f;
    m[8] = (2.0f * (x * z + y * w)) * s[2];
    m[9] = (2.0f * (y * z - x * w)) * s[2];
    m[10] = (1.0f - 2.0f * (x * x + y * y)) * s[2];
    m[11] = 0.0f;
    m[12] = t[0]; m[13] = t[1]; m[14] = t[2]; m[15] = 1.0f;
}

static void qnorm(float* q) {
    const float l = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (l < 1e-12f) { q[0] = q[1] = q[2] = 0.0f; q[3] = 1.0f; return; }
    for (int i = 0; i < 4; i++) q[i] /= l;
}

// The shorter way round, and plain interpolation where the two are so close
// that the angle between them is lost to rounding.
static void slerp(float* out, const float* a, const float* b0, float u) {
    float b[4] = {b0[0], b0[1], b0[2], b0[3]};
    float d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
    if (d < 0.0f) { d = -d; for (int i = 0; i < 4; i++) b[i] = -b[i]; }
    float ka = 1.0f - u, kb = u;
    if (d < 0.9995f) {
        const float th = std::acos(d);
        const float s = std::sin(th);
        ka = std::sin((1.0f - u) * th) / s;
        kb = std::sin(u * th) / s;
    }
    for (int i = 0; i < 4; i++) out[i] = a[i] * ka + b[i] * kb;
    qnorm(out);
}

// --- the loaded rig -----------------------------------------------------------------
struct Node {
    float t[3] = {0.0f, 0.0f, 0.0f};
    float r[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    float s[3] = {1.0f, 1.0f, 1.0f};
    float m[16];
    bool has_m = false;
    int parent = -1;
    std::vector<int> kids;
    int mesh = -1;
    int skin = -1;
};

struct Chan {
    int node = -1;
    int path = 0;    // 0 translation, 1 rotation, 2 scale
    int interp = 0;  // 0 LINEAR, 1 STEP, 2 CUBICSPLINE
    std::vector<float> in;
    std::vector<float> out;
};

struct Clip {
    std::string name;
    float len = 0.0f;
    std::vector<Chan> ch;
};

struct Rig {
    std::vector<Node> nodes;
    std::vector<int> order;       // every node, each after its parent
    // The skinning palette: entry i moves a corner by world[pal_node[i]] *
    // pal_ibm[i]. A skin's joints are entries; so is each mesh node that is
    // not skinned, with no inverse bind, which is how a rigid part -- a sword
    // on its own node -- follows its node's animation.
    std::vector<int> pal_node;
    std::vector<float> pal_ibm;   // 16 floats an entry
    std::vector<float> bp, bn;    // each corner before the palette moves it
    std::vector<unsigned short> cj;  // 4 palette entries a corner
    std::vector<float> cw;           // and their weights
    std::vector<Clip> clips;
    int tex = 0;
    bool loaded = false;
};

static const char* b64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static std::string unbase64(const std::string& in, size_t from) {
    std::string out;
    unsigned acc = 0;
    int bits = 0;
    for (size_t i = from; i < in.size(); i++) {
        const char c = in[i];
        if (c == '=') break;
        const char* f = std::strchr(b64, c);
        if (!f || !c) continue;
        acc = (acc << 6) | (unsigned)(f - b64);
        bits += 6;
        if (bits >= 8) { bits -= 8; out += (char)((acc >> bits) & 0xFF); }
    }
    return out;
}

static std::string read_all(const std::string& path) {
    std::FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return std::string();
    std::string out;
    char buf[65536];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof(buf), f)) > 0) out.append(buf, n);
    std::fclose(f);
    return out;
}

// A data: URI or a file beside the .gltf. Percent-escapes in a file name are
// undone, as a URI's are.
static std::string uri_bytes(const std::string& uri, const std::string& dir) {
    if (uri.compare(0, 5, "data:") == 0) {
        const size_t comma = uri.find(',');
        if (comma == std::string::npos || uri.rfind(";base64", comma) == std::string::npos) return std::string();
        return unbase64(uri, comma + 1);
    }
    std::string name;
    for (size_t i = 0; i < uri.size(); i++) {
        if (uri[i] == '%' && i + 2 < uri.size()) {
            const std::string h = uri.substr(i + 1, 2);
            name += (char)std::strtol(h.c_str(), nullptr, 16);
            i += 2;
        } else {
            name += uri[i];
        }
    }
    return read_all(dir + name);
}

struct Doc {
    J j;
    std::vector<std::string> bufs;
};

// One accessor as floats, `comps` to an element. Integer components come
// through as their values, or scaled to 0..1 (-1..1 signed) when the accessor
// says they are normalized -- which is how texture coordinates and weights
// are often stored. 0 for anything malformed or out of bounds.
static int acc(const Doc& d, int ai, std::vector<float>& out, int* comps_out) {
    const J* as = d.j.get("accessors");
    const J* a = as ? as->at((size_t)(ai < 0 ? 0 : ai)) : nullptr;
    if (ai < 0 || !a) return 0;
    if (a->get("sparse")) return 0;
    const std::string type = a->str("type");
    int comps = 0;
    if (type == "SCALAR") comps = 1;
    else if (type == "VEC2") comps = 2;
    else if (type == "VEC3") comps = 3;
    else if (type == "VEC4") comps = 4;
    else if (type == "MAT4") comps = 16;
    else return 0;
    const int ct = (int)a->num("componentType", 0);
    int cs = 0;
    if (ct == 5120 || ct == 5121) cs = 1;
    else if (ct == 5122 || ct == 5123) cs = 2;
    else if (ct == 5125 || ct == 5126) cs = 4;
    else return 0;
    const double cnt = a->num("count", -1);
    if (cnt < 0 || cnt > 50000000.0) return 0;
    const size_t count = (size_t)cnt;
    const J* nz = a->get("normalized");
    const bool norm = nz && nz->t == J::BOOL && nz->b;
    if (comps_out) *comps_out = comps;
    out.assign(count * (size_t)comps, 0.0f);
    const int vi = a->idx("bufferView");
    if (vi < 0) return 1;  // no view: all zeros, as the specification says
    const J* vs = d.j.get("bufferViews");
    const J* v = vs ? vs->at((size_t)vi) : nullptr;
    if (!v) return 0;
    const int bi = v->idx("buffer");
    if (bi < 0 || (size_t)bi >= d.bufs.size()) return 0;
    const std::string& buf = d.bufs[(size_t)bi];
    const size_t voff = (size_t)v->num("byteOffset", 0);
    const size_t vlen = (size_t)v->num("byteLength", 0);
    const size_t aoff = (size_t)a->num("byteOffset", 0);
    const size_t elem = (size_t)cs * (size_t)comps;
    const size_t stride = v->get("byteStride") ? (size_t)v->num("byteStride", 0) : elem;
    if (stride < elem) return 0;
    if (count == 0) return 1;
    const size_t need = aoff + stride * (count - 1) + elem;
    if (voff > buf.size() || vlen > buf.size() - voff || need > vlen) return 0;
    const unsigned char* base = (const unsigned char*)buf.data() + voff + aoff;
    for (size_t i = 0; i < count; i++) {
        const unsigned char* e = base + i * stride;
        for (int c = 0; c < comps; c++) {
            const unsigned char* q = e + (size_t)c * (size_t)cs;
            float x = 0.0f;
            switch (ct) {
                case 5126: { float f; std::memcpy(&f, q, 4); x = f; break; }
                case 5121: x = norm ? q[0] / 255.0f : (float)q[0]; break;
                case 5120: { const signed char sc = (signed char)q[0]; x = norm ? std::fmax(sc / 127.0f, -1.0f) : (float)sc; break; }
                case 5123: { unsigned short u; std::memcpy(&u, q, 2); x = norm ? u / 65535.0f : (float)u; break; }
                case 5122: { short sh; std::memcpy(&sh, q, 2); x = norm ? std::fmax(sh / 32767.0f, -1.0f) : (float)sh; break; }
                case 5125: { unsigned u; std::memcpy(&u, q, 4); x = (float)u; break; }
            }
            out[i * (size_t)comps + (size_t)c] = x;
        }
    }
    return 1;
}

static std::string dir_of(const std::string& path) {
    const size_t s = path.find_last_of("/\\");
    return s == std::string::npos ? std::string() : path.substr(0, s + 1);
}

// The file into a Doc: a .glb's JSON and its own binary chunk, or a .gltf's
// text with each buffer fetched from where its URI says.
static int open_doc(const std::string& path, Doc& d) {
    const std::string raw = read_all(path);
    if (raw.size() < 12) return 0;
    std::string json;
    std::string bin;
    bool glb = false;
    if (std::memcmp(raw.data(), "glTF", 4) == 0) {
        glb = true;
        unsigned ver = 0, total = 0;
        std::memcpy(&ver, raw.data() + 4, 4);
        std::memcpy(&total, raw.data() + 8, 4);
        if (ver != 2 || total > raw.size()) return 0;
        size_t at = 12;
        while (at + 8 <= total) {
            unsigned len = 0, kind = 0;
            std::memcpy(&len, raw.data() + at, 4);
            std::memcpy(&kind, raw.data() + at + 4, 4);
            at += 8;
            if (len > total - at) return 0;
            if (kind == 0x4E4F534Au && json.empty()) json = raw.substr(at, len);      // "JSON"
            else if (kind == 0x004E4942u && bin.empty()) bin = raw.substr(at, len);   // "BIN\0"
            at += (len + 3u) & ~3u;
        }
    } else {
        json = raw;
    }
    if (json.empty()) return 0;
    P p;
    p.s = json.data();
    p.e = json.data() + json.size();
    p.depth = 0;
    if (!val(p, d.j) || d.j.t != J::OBJ) return 0;
    const J* bs = d.j.get("buffers");
    const std::string dir = dir_of(path);
    for (size_t i = 0; bs && i < bs->size(); i++) {
        const J* b = bs->at(i);
        const std::string uri = b->str("uri");
        if (uri.empty()) {
            // Only the first buffer of a .glb may leave its URI out: it is the
            // binary chunk.
            d.bufs.push_back((glb && i == 0) ? bin : std::string());
        } else {
            d.bufs.push_back(uri_bytes(uri, dir));
        }
    }
    return 1;
}

static void world_of(const Rig& r, const std::vector<float>& local, std::vector<float>& world) {
    world.assign(r.nodes.size() * 16, 0.0f);
    for (int n : r.order) {
        const int par = r.nodes[(size_t)n].parent;
        if (par >= 0) mul(&world[(size_t)n * 16], &world[(size_t)par * 16], &local[(size_t)n * 16]);
        else std::memcpy(&world[(size_t)n * 16], &local[(size_t)n * 16], 16 * sizeof(float));
    }
}

// Moves every corner by its palette entries into ps / ns.
static void skin(const Rig& r, const std::vector<float>& world, std::vector<float>& ps, std::vector<float>& ns) {
    const size_t np = r.pal_node.size();
    std::vector<float> pal(np * 16);
    for (size_t i = 0; i < np; i++)
        mul(&pal[i * 16], &world[(size_t)r.pal_node[i] * 16], &r.pal_ibm[i * 16]);
    const size_t nc = r.bp.size() / 3;
    ps.resize(nc * 3);
    ns.resize(nc * 3);
    for (size_t c = 0; c < nc; c++) {
        const float x = r.bp[c * 3], y = r.bp[c * 3 + 1], z = r.bp[c * 3 + 2];
        const float nx = r.bn[c * 3], ny = r.bn[c * 3 + 1], nz = r.bn[c * 3 + 2];
        float ox = 0, oy = 0, oz = 0, mx = 0, my = 0, mz = 0;
        for (int k = 0; k < 4; k++) {
            const float w = r.cw[c * 4 + (size_t)k];
            if (w == 0.0f) continue;
            const float* m = &pal[(size_t)r.cj[c * 4 + (size_t)k] * 16];
            ox += w * (m[0] * x + m[4] * y + m[8] * z + m[12]);
            oy += w * (m[1] * x + m[5] * y + m[9] * z + m[13]);
            oz += w * (m[2] * x + m[6] * y + m[10] * z + m[14]);
            mx += w * (m[0] * nx + m[4] * ny + m[8] * nz);
            my += w * (m[1] * nx + m[5] * ny + m[9] * nz);
            mz += w * (m[2] * nx + m[6] * ny + m[10] * nz);
        }
        ps[c * 3] = ox; ps[c * 3 + 1] = oy; ps[c * 3 + 2] = oz;
        ns[c * 3] = mx; ns[c * 3 + 1] = my; ns[c * 3 + 2] = mz;
    }
}

// One channel's value at t, into v (3 or 4 floats).
static void sample(const Chan& ch, float t, float* v) {
    const int n = ch.path == 1 ? 4 : 3;
    const size_t keys = ch.in.size();
    const size_t per = (ch.interp == 2) ? (size_t)n * 3 : (size_t)n;
    if (keys == 0 || ch.out.size() < keys * per) return;
    const size_t mid = (ch.interp == 2) ? (size_t)n : 0;  // a cubic key is in-tangent, value, out-tangent
    if (keys == 1 || t <= ch.in[0]) { for (int i = 0; i < n; i++) v[i] = ch.out[mid + (size_t)i]; return; }
    if (t >= ch.in[keys - 1]) { for (int i = 0; i < n; i++) v[i] = ch.out[(keys - 1) * per + mid + (size_t)i]; return; }
    size_t lo = 0, hi = keys - 1;
    while (hi - lo > 1) {
        const size_t m = (lo + hi) / 2;
        if (ch.in[m] <= t) lo = m; else hi = m;
    }
    const float dt = ch.in[hi] - ch.in[lo];
    const float u = dt > 0.0f ? (t - ch.in[lo]) / dt : 0.0f;
    const float* a = &ch.out[lo * per];
    const float* b = &ch.out[hi * per];
    if (ch.interp == 1) {
        for (int i = 0; i < n; i++) v[i] = a[i];
    } else if (ch.interp == 2) {
        const float u2 = u * u, u3 = u2 * u;
        const float h00 = 2 * u3 - 3 * u2 + 1, h10 = u3 - 2 * u2 + u, h01 = -2 * u3 + 3 * u2, h11 = u3 - u2;
        for (int i = 0; i < n; i++)
            v[i] = h00 * a[n + i] + h10 * dt * a[2 * n + i] + h01 * b[n + i] + h11 * dt * b[i];
        if (n == 4) qnorm(v);
    } else if (n == 4) {
        slerp(v, a, b, u);
    } else {
        for (int i = 0; i < n; i++) v[i] = a[i] + (b[i] - a[i]) * u;
    }
}

static void pose_trs(const Rig& r, int clip, float t, std::vector<float>& T, std::vector<float>& R, std::vector<float>& S) {
    const size_t nn = r.nodes.size();
    T.resize(nn * 3); R.resize(nn * 4); S.resize(nn * 3);
    for (size_t i = 0; i < nn; i++) {
        std::memcpy(&T[i * 3], r.nodes[i].t, sizeof(r.nodes[i].t));
        std::memcpy(&R[i * 4], r.nodes[i].r, sizeof(r.nodes[i].r));
        std::memcpy(&S[i * 3], r.nodes[i].s, sizeof(r.nodes[i].s));
    }
    if (clip < 0 || (size_t)clip >= r.clips.size()) return;
    const Clip& c = r.clips[(size_t)clip];
    if (t < 0.0f) t = 0.0f;
    if (t > c.len) t = c.len;
    for (const Chan& ch : c.ch) {
        float* dst = ch.path == 0 ? &T[(size_t)ch.node * 3] : ch.path == 1 ? &R[(size_t)ch.node * 4] : &S[(size_t)ch.node * 3];
        sample(ch, t, dst);
    }
}

// The nodes' own transforms for a pose: matrices where the file gave a matrix
// and nothing animates the node, TRS otherwise.
static void locals(const Rig& r, const std::vector<float>& T, const std::vector<float>& R, const std::vector<float>& S,
                   const std::vector<char>& moved, std::vector<float>& local) {
    const size_t nn = r.nodes.size();
    local.resize(nn * 16);
    for (size_t i = 0; i < nn; i++) {
        if (r.nodes[i].has_m && !moved[i]) std::memcpy(&local[i * 16], r.nodes[i].m, 16 * sizeof(float));
        else trs(&local[i * 16], &T[i * 3], &R[i * 4], &S[i * 3]);
    }
}

}  // namespace __nexa_gltf

static std::vector<__nexa_gltf::Rig> __nexa_g3_rigs;
static int __nexa_g3_tex_bytes(const std::string& bytes, const std::string& path);

// The model's mesh, as gfx3d.draw builds it the first time, from p, n and t.
static void __nexa_g3_gltf_mesh(__nexa_G3Model& mm) {
    mm.mesh.two_sided = 1;
    const size_t nv = mm.p.size() / 3;
    mm.mesh.pos.resize(nv * 3);
    mm.mesh.nrm.resize(nv * 3);
    for (size_t i = 0; i < nv; i++) {
        mm.mesh.pos[i * 3]     = (mm.p[i * 3] - mm.cx) * mm.inv;
        mm.mesh.pos[i * 3 + 1] = (mm.p[i * 3 + 1] - mm.cy) * mm.inv;
        mm.mesh.pos[i * 3 + 2] = (mm.p[i * 3 + 2] - mm.cz) * mm.inv;
        float nx = mm.n[i * 3], ny = mm.n[i * 3 + 1], nz = mm.n[i * 3 + 2];
        float len = std::sqrt(nx * nx + ny * ny + nz * nz);
        len = (len < 1e-8f) ? 0.0f : 1.0f / len;
        mm.mesh.nrm[i * 3] = nx * len; mm.mesh.nrm[i * 3 + 1] = ny * len; mm.mesh.nrm[i * 3 + 2] = nz * len;
    }
    mm.mesh.uv = mm.t;
}

static int __nexa_g3_gltf_load(const std::string& path, __nexa_G3Model& m, __nexa_gltf::Rig& r) {
    using namespace __nexa_gltf;
    Doc d;
    if (!open_doc(path, d)) return 0;
    const J& j = d.j;
    const J* asset = j.get("asset");
    if (!asset || asset->str("version").compare(0, 2, "2.") != 0) return 0;

    // Nodes, and who is whose parent.
    const J* jn = j.get("nodes");
    const size_t nn = jn ? jn->size() : 0;
    r.nodes.resize(nn);
    for (size_t i = 0; i < nn; i++) {
        const J* o = jn->at(i);
        Node& n = r.nodes[i];
        const J* v;
        if ((v = o->get("translation")) && v->size() == 3) for (int k = 0; k < 3; k++) n.t[k] = (float)v->a[(size_t)k].n;
        if ((v = o->get("rotation")) && v->size() == 4) for (int k = 0; k < 4; k++) n.r[k] = (float)v->a[(size_t)k].n;
        if ((v = o->get("scale")) && v->size() == 3) for (int k = 0; k < 3; k++) n.s[k] = (float)v->a[(size_t)k].n;
        if ((v = o->get("matrix")) && v->size() == 16) {
            n.has_m = true;
            for (int k = 0; k < 16; k++) n.m[k] = (float)v->a[(size_t)k].n;
        }
        n.mesh = o->idx("mesh");
        n.skin = o->idx("skin");
        if ((v = o->get("children"))) {
            for (size_t k = 0; k < v->size(); k++) {
                const int c = (int)v->a[k].n;
                if (c < 0 || (size_t)c >= nn || c == (int)i) return 0;
                if (r.nodes[(size_t)c].parent >= 0) return 0;  // a node with two parents is not a tree
                n.kids.push_back(c);
                r.nodes[(size_t)c].parent = (int)i;
            }
        }
    }
    // Every node after its parent, from every root; a cycle leaves nodes out
    // and is refused.
    std::vector<int> drawn;  // the scene's nodes, which are the ones drawn
    {
        std::vector<int> stack;
        for (size_t i = nn; i-- > 0;) if (r.nodes[i].parent < 0) stack.push_back((int)i);
        while (!stack.empty()) {
            const int n = stack.back();
            stack.pop_back();
            r.order.push_back(n);
            const std::vector<int>& k = r.nodes[(size_t)n].kids;
            for (size_t i = k.size(); i-- > 0;) stack.push_back(k[i]);
        }
        if (r.order.size() != nn) return 0;
        std::vector<char> in_scene(nn, 0);
        const J* scs = j.get("scenes");
        const J* sc = scs ? scs->at((size_t)(j.idx("scene") < 0 ? 0 : j.idx("scene"))) : nullptr;
        const J* roots = sc ? sc->get("nodes") : nullptr;
        if (roots) {
            for (size_t i = 0; i < roots->size(); i++) {
                const int n0 = (int)roots->a[i].n;
                if (n0 < 0 || (size_t)n0 >= nn) continue;
                stack.push_back(n0);
                while (!stack.empty()) {
                    const int n = stack.back();
                    stack.pop_back();
                    in_scene[(size_t)n] = 1;
                    for (int c : r.nodes[(size_t)n].kids) stack.push_back(c);
                }
            }
        } else {
            for (size_t i = 0; i < nn; i++) in_scene[i] = 1;
        }
        for (int n : r.order) if (in_scene[(size_t)n]) drawn.push_back(n);
    }

    // The rest pose.
    std::vector<float> T, R, S, local, world;
    pose_trs(r, -1, 0.0f, T, R, S);
    std::vector<char> moved(nn, 0);
    locals(r, T, R, S, moved, local);
    world_of(r, local, world);

    const J* meshes = j.get("meshes");
    const J* accs = j.get("accessors");
    const J* skins = j.get("skins");
    std::vector<int> skin_base(skins ? skins->size() : 0, -1);
    int tex_image = -1;
    float id16[16];
    ident(id16);
    for (int ni : drawn) {
        const Node& node = r.nodes[(size_t)ni];
        const J* mesh = (meshes && node.mesh >= 0) ? meshes->at((size_t)node.mesh) : nullptr;
        if (!mesh) continue;
        // A skinned mesh's node transform is not used: its joints place it.
        int base = -1;
        int njoints = 0;
        if (node.skin >= 0 && skins && (size_t)node.skin < skins->size()) {
            const J* sk = skins->at((size_t)node.skin);
            const J* joints = sk->get("joints");
            njoints = joints ? (int)joints->size() : 0;
            if (njoints > 0 && skin_base[(size_t)node.skin] < 0) {
                std::vector<float> ibm;
                int comps = 0;
                const int ia = sk->idx("inverseBindMatrices");
                if (ia >= 0 && (!acc(d, ia, ibm, &comps) || comps != 16 || ibm.size() < (size_t)njoints * 16)) return 0;
                skin_base[(size_t)node.skin] = (int)r.pal_node.size();
                for (int k = 0; k < njoints; k++) {
                    const int jn0 = (int)joints->a[(size_t)k].n;
                    if (jn0 < 0 || (size_t)jn0 >= nn) return 0;
                    r.pal_node.push_back(jn0);
                    for (int q = 0; q < 16; q++) r.pal_ibm.push_back(ia >= 0 ? ibm[(size_t)k * 16 + (size_t)q] : id16[q]);
                }
            }
            base = skin_base[(size_t)node.skin];
        }
        int rigid = -1;  // this node's own palette entry, for corners without joints
        const J* prims = mesh->get("primitives");
        for (size_t pi = 0; prims && pi < prims->size(); pi++) {
            const J* pr = prims->at(pi);
            const int mode = pr->get("mode") ? (int)pr->num("mode", 4) : 4;
            if (mode != 4 && mode != 5 && mode != 6) continue;
            const J* at = pr->get("attributes");
            if (!at) continue;
            std::vector<float> pos, nrm, uv, jj, ww, ind;
            int c = 0;
            if (!acc(d, at->idx("POSITION"), pos, &c) || c != 3) continue;
            const size_t nv = pos.size() / 3;
            if (at->idx("NORMAL") >= 0 && (!acc(d, at->idx("NORMAL"), nrm, &c) || c != 3 || nrm.size() != pos.size())) nrm.clear();
            if (at->idx("TEXCOORD_0") >= 0 && (!acc(d, at->idx("TEXCOORD_0"), uv, &c) || c != 2 || uv.size() != nv * 2)) uv.clear();
            const bool skinned = base >= 0 && at->idx("JOINTS_0") >= 0 && at->idx("WEIGHTS_0") >= 0 &&
                                 acc(d, at->idx("JOINTS_0"), jj, &c) && c == 4 && jj.size() == nv * 4 &&
                                 acc(d, at->idx("WEIGHTS_0"), ww, &c) && c == 4 && ww.size() == nv * 4;
            if (!skinned && rigid < 0) {
                rigid = (int)r.pal_node.size();
                r.pal_node.push_back(ni);
                for (int q = 0; q < 16; q++) r.pal_ibm.push_back(id16[q]);
            }
            if (pr->idx("indices") >= 0) {
                if (!acc(d, pr->idx("indices"), ind, &c) || c != 1) continue;
            } else {
                ind.resize(nv);
                for (size_t i = 0; i < nv; i++) ind[i] = (float)i;
            }
            // Strips and fans as a list.
            std::vector<unsigned> tri;
            const size_t ni2 = ind.size();
            if (mode == 4) {
                for (size_t i = 0; i + 2 < ni2; i += 3) { tri.push_back((unsigned)ind[i]); tri.push_back((unsigned)ind[i + 1]); tri.push_back((unsigned)ind[i + 2]); }
            } else if (mode == 5) {
                for (size_t i = 0; i + 2 < ni2; i++) {
                    const bool odd = (i & 1) != 0;
                    tri.push_back((unsigned)ind[odd ? i + 1 : i]); tri.push_back((unsigned)ind[odd ? i : i + 1]); tri.push_back((unsigned)ind[i + 2]);
                }
            } else {
                for (size_t i = 1; i + 1 < ni2; i++) { tri.push_back((unsigned)ind[0]); tri.push_back((unsigned)ind[i]); tri.push_back((unsigned)ind[i + 1]); }
            }
            // The first texture any primitive wears is the model's.
            if (tex_image < 0) {
                const J* mats = j.get("materials");
                const J* mat = (mats && pr->idx("material") >= 0) ? mats->at((size_t)pr->idx("material")) : nullptr;
                const J* pbr = mat ? mat->get("pbrMetallicRoughness") : nullptr;
                const J* bct = pbr ? pbr->get("baseColorTexture") : nullptr;
                const J* texs = j.get("textures");
                const J* tx = (bct && texs && bct->idx("index") >= 0) ? texs->at((size_t)bct->idx("index")) : nullptr;
                if (tx && tx->idx("source") >= 0) tex_image = tx->idx("source");
            }
            for (size_t i = 0; i + 2 < tri.size(); i += 3) {
                if (tri[i] >= nv || tri[i + 1] >= nv || tri[i + 2] >= nv) continue;
                const float* a = &pos[(size_t)tri[i] * 3];
                const float* b = &pos[(size_t)tri[i + 1] * 3];
                const float* cc = &pos[(size_t)tri[i + 2] * 3];
                const float ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2];
                const float vx = cc[0] - a[0], vy = cc[1] - a[1], vz = cc[2] - a[2];
                const float fn[3] = {uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx};
                for (int k = 0; k < 3; k++) {
                    const size_t vi = tri[i + (size_t)k];
                    for (int q = 0; q < 3; q++) r.bp.push_back(pos[vi * 3 + (size_t)q]);
                    for (int q = 0; q < 3; q++) r.bn.push_back(nrm.empty() ? fn[q] : nrm[vi * 3 + (size_t)q]);
                    // glTF counts t down from the image's top, as gfx3d keeps it.
                    if (!uv.empty()) { m.t.push_back(uv[vi * 2]); m.t.push_back(uv[vi * 2 + 1]); }
                    if (skinned) {
                        float sum = 0.0f;
                        for (int q = 0; q < 4; q++) sum += ww[vi * 4 + (size_t)q];
                        for (int q = 0; q < 4; q++) {
                            const int jt = (int)jj[vi * 4 + (size_t)q];
                            const float w = (sum > 1e-8f) ? ww[vi * 4 + (size_t)q] / sum : (q == 0 ? 1.0f : 0.0f);
                            r.cj.push_back((unsigned short)((jt >= 0 && jt < njoints) ? base + jt : base));
                            r.cw.push_back((jt >= 0 && jt < njoints) ? w : 0.0f);
                        }
                    } else {
                        r.cj.push_back((unsigned short)rigid); r.cw.push_back(1.0f);
                        for (int q = 0; q < 3; q++) { r.cj.push_back(0); r.cw.push_back(0.0f); }
                    }
                }
            }
            // A model is one texture or none: corners of a primitive without
            // coordinates would otherwise leave the list short.
            if (!m.t.empty() && m.t.size() != r.bp.size() / 3 * 2) m.t.resize(r.bp.size() / 3 * 2, 0.0f);
        }
    }
    if (r.bp.empty()) return 0;
    if (r.pal_node.size() > 65535) return 0;

    // Animations.
    const J* anims = j.get("animations");
    for (size_t ai = 0; anims && ai < anims->size(); ai++) {
        const J* an = anims->at(ai);
        Clip clip;
        clip.name = an->str("name");
        const J* chans = an->get("channels");
        const J* samps = an->get("samplers");
        for (size_t ci = 0; chans && samps && ci < chans->size(); ci++) {
            const J* ch = chans->at(ci);
            const J* tg = ch->get("target");
            const J* sp = samps->at((size_t)(ch->idx("sampler") < 0 ? 0 : ch->idx("sampler")));
            if (!tg || !sp || ch->idx("sampler") < 0) continue;
            Chan c;
            c.node = tg->idx("node");
            const std::string p = tg->str("path");
            if (c.node < 0 || (size_t)c.node >= nn) continue;
            if (p == "translation") c.path = 0;
            else if (p == "rotation") c.path = 1;
            else if (p == "scale") c.path = 2;
            else continue;  // morph weights are not read
            const std::string ip = sp->str("interpolation");
            c.interp = ip == "STEP" ? 1 : ip == "CUBICSPLINE" ? 2 : 0;
            int comps = 0;
            if (!acc(d, sp->idx("input"), c.in, &comps) || comps != 1) continue;
            if (!acc(d, sp->idx("output"), c.out, &comps) || comps != (c.path == 1 ? 4 : 3)) continue;
            if (c.in.empty()) continue;
            if (c.in.back() > clip.len) clip.len = c.in.back();
            clip.ch.push_back(std::move(c));
        }
        r.clips.push_back(std::move(clip));
    }

    // The picture, decoded as gfx3d.texture decodes one.
    const J* images = j.get("images");
    const J* img = (images && tex_image >= 0) ? images->at((size_t)tex_image) : nullptr;
    if (img) {
        std::string bytes;
        const int vi = img->idx("bufferView");
        const J* views = j.get("bufferViews");
        const J* v = (views && vi >= 0) ? views->at((size_t)vi) : nullptr;
        if (v) {
            const int bi = v->idx("buffer");
            const size_t off = (size_t)v->num("byteOffset", 0), len = (size_t)v->num("byteLength", 0);
            if (bi >= 0 && (size_t)bi < d.bufs.size() && off <= d.bufs[(size_t)bi].size() &&
                len <= d.bufs[(size_t)bi].size() - off)
                bytes = d.bufs[(size_t)bi].substr(off, len);
        } else if (!img->str("uri").empty()) {
            bytes = uri_bytes(img->str("uri"), dir_of(path));
        }
        if (!bytes.empty()) {
            if (__nexa_g3_texs.empty()) {
                __nexa_g3_texs.emplace_back();
                __nexa_g3_tex_paths.push_back("");
            }
            r.tex = __nexa_g3_tex_bytes(bytes, path + "#image" + std::to_string(tex_image));
        }
    }

    // The model in its rest pose, sized as gfx3d.model sizes an .obj.
    std::vector<float> ps, ns;
    skin(r, world, ps, ns);
    m.p = ps;
    m.n = ns;
    float lo[3] = {m.p[0], m.p[1], m.p[2]};
    float hi[3] = {m.p[0], m.p[1], m.p[2]};
    for (size_t i = 0; i + 2 < m.p.size(); i += 3) {
        for (int k = 0; k < 3; k++) {
            if (m.p[i + (size_t)k] < lo[k]) lo[k] = m.p[i + (size_t)k];
            if (m.p[i + (size_t)k] > hi[k]) hi[k] = m.p[i + (size_t)k];
        }
    }
    m.cx = (lo[0] + hi[0]) * 0.5f;
    m.cy = (lo[1] + hi[1]) * 0.5f;
    m.cz = (lo[2] + hi[2]) * 0.5f;
    float span = hi[0] - lo[0];
    if (hi[1] - lo[1] > span) span = hi[1] - lo[1];
    if (hi[2] - lo[2] > span) span = hi[2] - lo[2];
    m.inv = (span > 1e-9f) ? (1.0f / span) : 1.0f;
    r.loaded = true;
    return 1;
}

// Loading needs no window, as gfx3d.model needs none, and the same path twice
// is the same handle.
static int __nexa_gfx3d_gltf(const std::string& path) {
    if (path.empty()) return 0;
    if (__nexa_g3_models.empty()) {
        __nexa_G3Model zero;
        zero.cx = 0.0f; zero.cy = 0.0f; zero.cz = 0.0f; zero.inv = 1.0f;
        __nexa_g3_models.push_back(zero);
        __nexa_g3_model_paths.push_back(std::string());
    }
    for (size_t i = 1; i < __nexa_g3_model_paths.size(); i++) {
        if (__nexa_g3_model_paths[i] == path) return (int)i;
    }
    __nexa_G3Model m;
    m.cx = 0.0f; m.cy = 0.0f; m.cz = 0.0f; m.inv = 1.0f;
    __nexa_gltf::Rig r;
    if (!__nexa_g3_gltf_load(path, m, r)) return 0;
    __nexa_g3_models.push_back(m);
    __nexa_g3_model_paths.push_back(path);
    if (__nexa_g3_rigs.size() < __nexa_g3_models.size()) __nexa_g3_rigs.resize(__nexa_g3_models.size());
    __nexa_g3_rigs[__nexa_g3_models.size() - 1] = std::move(r);
    return (int)__nexa_g3_models.size() - 1;
}

static __nexa_gltf::Rig* __nexa_g3_rig(int id) {
    if (id < 1 || (size_t)id >= __nexa_g3_rigs.size() || (size_t)id >= __nexa_g3_models.size()) return nullptr;
    __nexa_gltf::Rig& r = __nexa_g3_rigs[(size_t)id];
    return r.loaded ? &r : nullptr;
}

static int __nexa_gfx3d_model_texture(int id) {
    const __nexa_gltf::Rig* r = __nexa_g3_rig(id);
    return r ? r->tex : 0;
}

static int __nexa_gfx3d_clips(int id) {
    const __nexa_gltf::Rig* r = __nexa_g3_rig(id);
    return r ? (int)r->clips.size() : 0;
}

static int __nexa_gfx3d_clip(int id, const std::string& name) {
    const __nexa_gltf::Rig* r = __nexa_g3_rig(id);
    if (!r) return -1;
    for (size_t i = 0; i < r->clips.size(); i++) if (r->clips[i].name == name) return (int)i;
    return -1;
}

static double __nexa_gfx3d_clip_length(int id, int clip) {
    const __nexa_gltf::Rig* r = __nexa_g3_rig(id);
    if (!r || clip < 0 || (size_t)clip >= r->clips.size()) return 0.0;
    return (double)r->clips[(size_t)clip].len;
}

static int __nexa_gfx3d_pose(int id, int clip, double t, int clip2, double t2, double w) {
    __nexa_gltf::Rig* rp = __nexa_g3_rig(id);
    if (!rp) return 0;
    __nexa_gltf::Rig& r = *rp;
    const int nclips = (int)r.clips.size();
    if (clip < -1 || clip >= nclips || clip2 < -1 || clip2 >= nclips) return 0;
    if (!(w > 0.0)) w = 0.0;
    if (w > 1.0) w = 1.0;
    std::vector<float> T, R, S;
    __nexa_gltf::pose_trs(r, clip, (float)t, T, R, S);
    const size_t nn = r.nodes.size();
    std::vector<char> moved(nn, 0);
    if (clip >= 0) for (const __nexa_gltf::Chan& c : r.clips[(size_t)clip].ch) moved[(size_t)c.node] = 1;
    if (w > 0.0) {
        std::vector<float> T2, R2, S2;
        __nexa_gltf::pose_trs(r, clip2, (float)t2, T2, R2, S2);
        if (clip2 >= 0) for (const __nexa_gltf::Chan& c : r.clips[(size_t)clip2].ch) moved[(size_t)c.node] = 1;
        const float u = (float)w;
        for (size_t i = 0; i < nn; i++) {
            for (int k = 0; k < 3; k++) {
                T[i * 3 + (size_t)k] += (T2[i * 3 + (size_t)k] - T[i * 3 + (size_t)k]) * u;
                S[i * 3 + (size_t)k] += (S2[i * 3 + (size_t)k] - S[i * 3 + (size_t)k]) * u;
            }
            __nexa_gltf::slerp(&R[i * 4], &R[i * 4], &R2[i * 4], u);
        }
    }
    std::vector<float> local, world, ps, ns;
    __nexa_gltf::locals(r, T, R, S, moved, local);
    __nexa_gltf::world_of(r, local, world);
    __nexa_gltf::skin(r, world, ps, ns);
    __nexa_G3Model& mm = __nexa_g3_models[(size_t)id];
    mm.p.swap(ps);
    mm.n.swap(ns);
    __nexa_g3_gltf_mesh(mm);
    // The colours were worked out for the corners as they were; the slots
    // keep their GPU buffers and are filled again at the next draw.
    mm.mesh.n_lit = 0;
    mm.mesh.pos_dirty = 1;
    return 1;
}

static int __nexa_gfx3d_pose(int id, int clip, double t) {
    return __nexa_gfx3d_pose(id, clip, t, -1, 0.0, 0.0);
}
)NEXA_GLTF";
}

// The two hooks, spliced in only for a program that loads glTF:
//
// The mesh learns that its corners moved, and the GL paths send them again.
// (The fixed-function path reads them from memory at every draw, and Vulkan
// copies them at every draw, so neither needs telling.)
inline void gfx3dApplyGltfRuntime(std::string& s) {
    auto put = [&](const std::string& from, const std::string& to) {
        const size_t at = s.find(from);
        if (at == std::string::npos) return;
        s.replace(at, from.size(), to);
    };
    put("    unsigned gl_uv = 0;      // WebGL / 3.3: uv, the same\n    unsigned gl_gen = 0;\n};\n",
        "    unsigned gl_uv = 0;      // WebGL / 3.3: uv, the same\n    unsigned gl_gen = 0;\n"
        "    int pos_dirty = 0;       // gfx3d.pose moved the corners: send pos again\n};\n");
    put("        __nexa_g33.BufferData(NEXA_GL_ARRAY_BUFFER, (__nexa_GLsizeiptr)(m.pos.size() * sizeof(float)),\n"
        "                              m.pos.data(), NEXA_GL_STATIC_DRAW);\n    }\n",
        "        __nexa_g33.BufferData(NEXA_GL_ARRAY_BUFFER, (__nexa_GLsizeiptr)(m.pos.size() * sizeof(float)),\n"
        "                              m.pos.data(), NEXA_GL_STATIC_DRAW);\n    }\n"
        "    if (m.pos_dirty) {\n"
        "        __nexa_g33.BindBuffer(NEXA_GL_ARRAY_BUFFER, m.gl_pos);\n"
        "        __nexa_g33.BufferData(NEXA_GL_ARRAY_BUFFER, (__nexa_GLsizeiptr)(m.pos.size() * sizeof(float)),\n"
        "                              m.pos.data(), NEXA_GL_DYNAMIC_DRAW);\n"
        "        m.pos_dirty = 0;\n"
        "    }\n");
    put("        glBufferData(NEXA_GL_ARRAY_BUFFER, (__nexa_GLsizeiptr)(m.pos.size() * sizeof(float)),\n"
        "                     m.pos.data(), NEXA_GL_STATIC_DRAW);\n    }\n",
        "        glBufferData(NEXA_GL_ARRAY_BUFFER, (__nexa_GLsizeiptr)(m.pos.size() * sizeof(float)),\n"
        "                     m.pos.data(), NEXA_GL_STATIC_DRAW);\n    }\n"
        "    if (m.pos_dirty) {\n"
        "        glBindBuffer(NEXA_GL_ARRAY_BUFFER, m.gl_pos);\n"
        "        glBufferData(NEXA_GL_ARRAY_BUFFER, (__nexa_GLsizeiptr)(m.pos.size() * sizeof(float)),\n"
        "                     m.pos.data(), NEXA_GL_DYNAMIC_DRAW);\n"
        "        m.pos_dirty = 0;\n"
        "    }\n");
}

// gfx3d.texture split in two, so that a picture that is already in memory --
// a glTF file's own -- is decoded and sized by the same code a file is.
inline void gfx3dApplyGltfTexture(std::string& s) {
    auto put = [&](const std::string& from, const std::string& to) {
        const size_t at = s.find(from);
        if (at == std::string::npos) return;
        s.replace(at, from.size(), to);
    };
    put("static int __nexa_gfx3d_texture(const std::string& path) {\n",
        "static int __nexa_g3_tex_bytes(const std::string& bytes, const std::string& path);\n"
        "static int __nexa_gfx3d_texture(const std::string& path) {\n");
    put("    std::string bytes = __nexa_gfx_read_file(path);\n    if (bytes.empty()) return 0;\n",
        "    return __nexa_g3_tex_bytes(__nexa_gfx_read_file(path), path);\n"
        "}\n\n"
        "// The decoding half, for a picture from a file or from memory; path is the\n"
        "// name the table knows it by.\n"
        "static int __nexa_g3_tex_bytes(const std::string& bytes, const std::string& path) {\n"
        "    if (bytes.empty()) return 0;\n");
}
