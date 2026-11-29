// gfx3d.terrain(h, x, y, z, w, d, height) and gfx3d.ground(x, z): ground
// made from a grey height image, and how high it is at a point.
//
// The image is laid over a w by d rectangle centred on (x, z): black is y,
// white is y + height. It is sampled at up to 129 points a side, smoothed a
// little (an 8-bit image steps in 1/255ths of its height, which a light
// shows as terraces), and built as one mesh in the world's coordinates, as
// gfx3d.merged builds one: drawn with gfx3d.draw(t, 0, 0, 0, 1.0, r, g, b),
// lit with smooth normals, and wearing a gfx3d.use texture by world
// position, so gfx3d.use(t, size) tiles it every size units across hill and
// valley alike.
//
// Kept beside the mesh, worked out once: where water would stand and where
// it would run. Water stands where the ground is lower than everything
// around it -- each hollow is filled to the point it would spill over (a
// priority flood from the edges inward), and that level and the hollow's
// floor are kept for each point of it. Water runs downhill: each point sends
// what falls on it, and everything sent to it, to its lowest neighbour, and
// the count that passes through a point says how much of the hill drains
// across it -- a channel down a slope, a stream in a valley's floor. And how
// far each point lies below the ground around it, which is where snow
// gathers first and what the wind strips last. gfx3d.weather reads all
// three; a program without weather carries them for nothing but their few
// lines of setup.
//
// gfx3d.ground answers the height of the most recently built terrain under
// (x, z), the same triangles the mesh is drawn with, so something set on it
// sits on it; 0 where no terrain is.

inline std::string gfx3dTerrainCpp() {
    return R"NEXA_TR(
// --- gfx3d.terrain ------------------------------------------------------------
#include <algorithm>

struct __nexa_G3Terr {
    int model = 0;
    float x0 = 0.0f, z0 = 0.0f;    // the corner at the least x and z
    float cw = 1.0f, cd = 1.0f;    // one cell's size
    int nx = 0, nz = 0;            // cells across; (nx + 1) * (nz + 1) points
    std::vector<float> H;          // the ground at each point
    std::vector<int> basin;        // the hollow each point lies in, or -1
    std::vector<float> floor_, spill;   // each hollow's lowest point and the level it spills at
    std::vector<float> flow;       // how much drains across it, 0..1
    std::vector<float> hollow;     // metres below the ground around it (negative on a crest)
    int seen = 0;                  // drawn this frame
};
static std::vector<__nexa_G3Terr> __nexa_g3_terrs;

static float __nexa_g3_tr_texel(const __nexa_G3Tex& t, float u, float v) {
    float fx = u * (float)(t.w - 1), fy = v * (float)(t.h - 1);
    int x0 = (int)fx, y0 = (int)fy;
    x0 = x0 < 0 ? 0 : (x0 > t.w - 1 ? t.w - 1 : x0);
    y0 = y0 < 0 ? 0 : (y0 > t.h - 1 ? t.h - 1 : y0);
    const int x1 = x0 + 1 < t.w ? x0 + 1 : x0, y1 = y0 + 1 < t.h ? y0 + 1 : y0;
    const float ax = fx - (float)x0, ay = fy - (float)y0;
    auto g = [&](int x, int y) {
        const unsigned char* p = t.px.data() + ((size_t)y * t.w + x) * 4;
        return ((float)p[0] + (float)p[1] + (float)p[2]) * (1.0f / 765.0f);
    };
    return (g(x0, y0) * (1.0f - ax) + g(x1, y0) * ax) * (1.0f - ay) + (g(x0, y1) * (1.0f - ax) + g(x1, y1) * ax) * ay;
}

// Each hollow filled to its brim, and the brim and floor of each kept; then
// the water's way downhill, and how far each point lies below its
// surroundings.
static void __nexa_g3_tr_water_ways(__nexa_G3Terr& T) {
    const int W = T.nx + 1, D = T.nz + 1, N = W * D;
    std::vector<float> F(T.H);
    std::vector<unsigned char> done((size_t)N, 0);
    // A heap of (level, point), lowest first, started from the edge: water
    // there runs off the map.
    std::vector<std::pair<float, int> > heap;
    auto push = [&](float lv, int i) { heap.push_back(std::make_pair(-lv, i)); std::push_heap(heap.begin(), heap.end()); };
    for (int k = 0; k < D; k++) for (int i = 0; i < W; i++) {
        if (i == 0 || k == 0 || i == W - 1 || k == D - 1) { done[(size_t)(k * W + i)] = 1; push(F[(size_t)(k * W + i)], k * W + i); }
    }
    while (!heap.empty()) {
        std::pop_heap(heap.begin(), heap.end());
        const float lv = -heap.back().first;
        const int c = heap.back().second;
        heap.pop_back();
        const int ci = c % W, ck = c / W;
        static const int di[4] = { 1, -1, 0, 0 }, dk[4] = { 0, 0, 1, -1 };
        for (int q = 0; q < 4; q++) {
            const int ni = ci + di[q], nk = ck + dk[q];
            if (ni < 0 || nk < 0 || ni >= W || nk >= D) continue;
            const int n = nk * W + ni;
            if (done[(size_t)n]) continue;
            done[(size_t)n] = 1;
            if (F[(size_t)n] < lv) F[(size_t)n] = lv;
            push(F[(size_t)n], n);
        }
    }
    // The hollows: points standing under their level, joined to their
    // neighbours that do. A hollow shallower than a couple of centimetres is
    // the image's grain, not a hollow.
    T.basin.assign((size_t)N, -1);
    T.floor_.clear(); T.spill.clear();
    std::vector<int> stack;
    for (int p = 0; p < N; p++) {
        if (T.basin[(size_t)p] >= 0 || F[(size_t)p] - T.H[(size_t)p] < 1e-4f) continue;
        const int id = (int)T.floor_.size();
        float lo = T.H[(size_t)p], hi = F[(size_t)p];
        std::vector<int> members;
        stack.push_back(p);
        T.basin[(size_t)p] = id;
        while (!stack.empty()) {
            const int c = stack.back();
            stack.pop_back();
            members.push_back(c);
            lo = T.H[(size_t)c] < lo ? T.H[(size_t)c] : lo;
            hi = F[(size_t)c] > hi ? F[(size_t)c] : hi;
            const int ci = c % W, ck = c / W;
            for (int q = 0; q < 4; q++) {
                const int ni = ci + (q == 0) - (q == 1), nk = ck + (q == 2) - (q == 3);
                if (ni < 0 || nk < 0 || ni >= W || nk >= D) continue;
                const int n = nk * W + ni;
                if (T.basin[(size_t)n] >= 0 || F[(size_t)n] - T.H[(size_t)n] < 1e-4f) continue;
                T.basin[(size_t)n] = id;
                stack.push_back(n);
            }
        }
        if (hi - lo < 0.02f) {
            for (int c : members) T.basin[(size_t)c] = -2;
            continue;
        }
        T.floor_.push_back(lo);
        T.spill.push_back(hi);
    }
    for (int p = 0; p < N; p++) if (T.basin[(size_t)p] == -2) T.basin[(size_t)p] = -1;
    // Downhill, over the filled ground so a hollow passes its water on:
    // highest first, each point to its lowest neighbour still to come.
    std::vector<int> order((size_t)N);
    for (int p = 0; p < N; p++) order[(size_t)p] = p;
    std::sort(order.begin(), order.end(), [&](int a, int b) {
        return F[(size_t)a] != F[(size_t)b] ? F[(size_t)a] > F[(size_t)b] : T.H[(size_t)a] > T.H[(size_t)b];
    });
    std::vector<int> rank((size_t)N);
    for (int r = 0; r < N; r++) rank[(size_t)order[(size_t)r]] = r;
    std::vector<float> acc((size_t)N, 1.0f);
    for (int r = 0; r < N; r++) {
        const int c = order[(size_t)r];
        const int ci = c % W, ck = c / W;
        int best = -1;
        float bl = 1e30f;
        for (int dk2 = -1; dk2 <= 1; dk2++) for (int di2 = -1; di2 <= 1; di2++) {
            if (!di2 && !dk2) continue;
            const int ni = ci + di2, nk = ck + dk2;
            if (ni < 0 || nk < 0 || ni >= W || nk >= D) continue;
            const int n = nk * W + ni;
            if (rank[(size_t)n] <= r) continue;
            const float lv = F[(size_t)n] + ((di2 && dk2) ? 0.0f : -1e-6f);
            if (lv < bl) { bl = lv; best = n; }
        }
        if (best >= 0) acc[(size_t)best] += acc[(size_t)c];
    }
    // A cell of the image drains its own patch; a stream shows once a
    // stretch of ground the size of a small field runs through one point.
    const float area = T.cw * T.cd;
    T.flow.assign((size_t)N, 0.0f);
    for (int p = 0; p < N; p++) {
        const float m2 = acc[(size_t)p] * area;
        float f = (std::log(m2 > 1.0f ? m2 : 1.0f) - std::log(120.0f)) / (std::log(4000.0f) - std::log(120.0f));
        T.flow[(size_t)p] = f < 0.0f ? 0.0f : (f > 1.0f ? 1.0f : f);
    }
    // Below the ground around: the ground blurred over about four metres,
    // less the ground.
    int rad = (int)(2.0f / (T.cw < T.cd ? T.cw : T.cd) + 0.5f);
    rad = rad < 1 ? 1 : (rad > 8 ? 8 : rad);
    std::vector<float> a(T.H), b((size_t)N);
    for (int pass = 0; pass < 2; pass++) {
        for (int k = 0; k < D; k++) for (int i = 0; i < W; i++) {
            float s = 0.0f; int n = 0;
            for (int o = -rad; o <= rad; o++) { const int j = i + o; if (j >= 0 && j < W) { s += a[(size_t)(k * W + j)]; n++; } }
            b[(size_t)(k * W + i)] = s / (float)n;
        }
        for (int k = 0; k < D; k++) for (int i = 0; i < W; i++) {
            float s = 0.0f; int n = 0;
            for (int o = -rad; o <= rad; o++) { const int j = k + o; if (j >= 0 && j < D) { s += b[(size_t)(j * W + i)]; n++; } }
            a[(size_t)(k * W + i)] = s / (float)n;
        }
    }
    T.hollow.resize((size_t)N);
    for (int p = 0; p < N; p++) T.hollow[(size_t)p] = a[(size_t)p] - T.H[(size_t)p];
}

static int __nexa_gfx3d_terrain(int h, double cx, double y, double cz, double w, double d, double height) {
    if (h < 1 || (size_t)h >= __nexa_g3_texs.size() || __nexa_g3_texs[(size_t)h].px.empty()) return 0;
    if (w <= 0.0 || d <= 0.0) return 0;
    const __nexa_G3Tex& tex = __nexa_g3_texs[(size_t)h];
    __nexa_G3Terr T;
    T.nx = tex.w - 1 < 128 ? tex.w - 1 : 128;
    T.nz = tex.h - 1 < 128 ? tex.h - 1 : 128;
    T.nx = T.nx < 1 ? 1 : T.nx; T.nz = T.nz < 1 ? 1 : T.nz;
    T.x0 = (float)(cx - w * 0.5); T.z0 = (float)(cz - d * 0.5);
    T.cw = (float)w / (float)T.nx; T.cd = (float)d / (float)T.nz;
    const int W = T.nx + 1, D = T.nz + 1;
    // Sampled, then smoothed by a 3x3 tent so the image's steps do not show
    // in the light.
    std::vector<float> raw((size_t)W * D);
    for (int k = 0; k < D; k++) for (int i = 0; i < W; i++)
        raw[(size_t)(k * W + i)] = __nexa_g3_tr_texel(tex, (float)i / (float)T.nx, (float)k / (float)T.nz);
    T.H.resize(raw.size());
    for (int k = 0; k < D; k++) for (int i = 0; i < W; i++) {
        float s = 0.0f, n = 0.0f;
        for (int b = -1; b <= 1; b++) for (int a = -1; a <= 1; a++) {
            const int ii = i + a, kk = k + b;
            if (ii < 0 || kk < 0 || ii >= W || kk >= D) continue;
            const float wt = (a ? 1.0f : 2.0f) * (b ? 1.0f : 2.0f);
            s += raw[(size_t)(kk * W + ii)] * wt; n += wt;
        }
        T.H[(size_t)(k * W + i)] = (float)y + (float)height * (s / n);
    }
    __nexa_g3_tr_water_ways(T);
    // The mesh: two triangles a cell, wound to face up, with each point's
    // normal from the slope around it.
    __nexa_G3Model m;
    m.cx = 0.0f; m.cy = 0.0f; m.cz = 0.0f; m.inv = 1.0f;
    m.world = 1;
    auto P = [&](int i, int k) { return T.H[(size_t)(k * W + i)]; };
    auto corner = [&](int i, int k) {
        const float px = T.x0 + (float)i * T.cw, pz = T.z0 + (float)k * T.cd, py = P(i, k);
        m.p.push_back(px); m.p.push_back(py); m.p.push_back(pz);
        const int i0 = i > 0 ? i - 1 : i, i1 = i < T.nx ? i + 1 : i;
        const int k0 = k > 0 ? k - 1 : k, k1 = k < T.nz ? k + 1 : k;
        const float gx = (P(i1, k) - P(i0, k)) / ((float)(i1 - i0) * T.cw);
        const float gz = (P(i, k1) - P(i, k0)) / ((float)(k1 - k0) * T.cd);
        const float l = 1.0f / std::sqrt(gx * gx + 1.0f + gz * gz);
        m.n.push_back(-gx * l); m.n.push_back(l); m.n.push_back(-gz * l);
        m.t.push_back(px); m.t.push_back(pz);
    };
    for (int k = 0; k < T.nz; k++) for (int i = 0; i < T.nx; i++) {
        corner(i, k); corner(i, k + 1); corner(i + 1, k);
        corner(i + 1, k); corner(i, k + 1); corner(i + 1, k + 1);
    }
    if (__nexa_g3_models.empty()) {
        __nexa_G3Model zero;
        zero.cx = 0.0f; zero.cy = 0.0f; zero.cz = 0.0f; zero.inv = 1.0f;
        __nexa_g3_models.push_back(zero);
        __nexa_g3_model_paths.push_back(std::string());
    }
    __nexa_g3_models.push_back(m);
    __nexa_g3_model_paths.push_back(std::string("\x01terrain"));
    T.model = (int)__nexa_g3_models.size() - 1;
    __nexa_g3_terrs.push_back(std::move(T));
    return __nexa_g3_terrs.back().model;
}

// The terrain under (px, pz), newest first, and where in it: cell i, k and
// the point's place across the cell. Only one drawn this frame, if asked.
static const __nexa_G3Terr* __nexa_g3_tr_find(float px, float pz, int drawn, int* ci, int* ck, float* fu, float* fv) {
    for (size_t n = __nexa_g3_terrs.size(); n-- > 0; ) {
        const __nexa_G3Terr& T = __nexa_g3_terrs[n];
        if (drawn && !T.seen) continue;
        const float u = (px - T.x0) / T.cw, v = (pz - T.z0) / T.cd;
        if (u < 0.0f || v < 0.0f || u > (float)T.nx || v > (float)T.nz) continue;
        int i = (int)u, k = (int)v;
        i = i >= T.nx ? T.nx - 1 : i; k = k >= T.nz ? T.nz - 1 : k;
        *ci = i; *ck = k; *fu = u - (float)i; *fv = v - (float)k;
        return &T;
    }
    return nullptr;
}

// A value kept at each point, between them as the mesh's triangles have it.
static float __nexa_g3_tr_lerp(const __nexa_G3Terr& T, const std::vector<float>& A, int i, int k, float fu, float fv) {
    const int W = T.nx + 1;
    const float a = A[(size_t)(k * W + i)], b = A[(size_t)(k * W + i + 1)];
    const float c = A[(size_t)((k + 1) * W + i)], e = A[(size_t)((k + 1) * W + i + 1)];
    // The cell's split runs from (i + 1, k) to (i, k + 1).
    if (fu + fv <= 1.0f) return a + (b - a) * fu + (c - a) * fv;
    return e + (c - e) * (1.0f - fu) + (b - e) * (1.0f - fv);
}

static double __nexa_gfx3d_ground(double x, double z) {
    int i, k; float fu, fv;
    const __nexa_G3Terr* T = __nexa_g3_tr_find((float)x, (float)z, 0, &i, &k, &fu, &fv);
    return T ? (double)__nexa_g3_tr_lerp(*T, T->H, i, k, fu, fv) : 0.0;
}

// --- what the weather asks of it -----------------------------------------------

// A hollow's water at wetness w: it fills from its floor as the rain goes on,
// to within a little of its brim in a long rain, and no deeper than most of
// a metre however deep the hollow.
static float __nexa_g3_tr_basin_level(const __nexa_G3Terr& T, int b, float w) {
    float f = (w - 0.2f) / 0.8f;
    f = f < 0.0f ? 0.0f : (f > 1.0f ? 1.0f : f);
    f = f * f * (3.0f - 2.0f * f);
    const float depth = T.spill[(size_t)b] - T.floor_[(size_t)b];
    const float most = depth * 0.92f < 0.7f ? depth * 0.92f : 0.7f;
    return T.floor_[(size_t)b] + most * f;
}

static void __nexa_g3_tr_frame(void) {
    for (__nexa_G3Terr& T : __nexa_g3_terrs) T.seen = 0;
}

// Which terrains were drawn this frame, as one number.
static unsigned __nexa_g3_tr_seen_sig(void) {
    unsigned s = 0;
    for (size_t i = 0; i < __nexa_g3_terrs.size(); i++) if (__nexa_g3_terrs[i].seen) s += 1u + (unsigned)i * 7u;
    return s;
}

static void __nexa_g3_tr_seen(const __nexa_G3Mesh* m) {
    for (__nexa_G3Terr& T : __nexa_g3_terrs)
        if ((size_t)T.model < __nexa_g3_models.size() && &__nexa_g3_models[(size_t)T.model].mesh == m) T.seen = 1;
}

// Whether (px, py, pz) lies on a terrain drawn this frame and, if so, how far
// it lies below the ground around it, how much water drains across it, and
// how deep the standing water over it is at wetness w.
static int __nexa_g3_tr_at(float px, float py, float pz, float w, float* hol, float* flo, float* dep) {
    int i, k; float fu, fv;
    const __nexa_G3Terr* T = __nexa_g3_tr_find(px, pz, 1, &i, &k, &fu, &fv);
    if (!T) return 0;
    const float g = __nexa_g3_tr_lerp(*T, T->H, i, k, fu, fv);
    if (std::fabs(py - g) > 0.2f) return 0;
    *hol = __nexa_g3_tr_lerp(*T, T->hollow, i, k, fu, fv);
    *flo = __nexa_g3_tr_lerp(*T, T->flow, i, k, fu, fv);
    *dep = 0.0f;
    const int W = T->nx + 1;
    float lv = -1e30f;
    for (int q = 0; q < 4; q++) {
        const int b = T->basin[(size_t)((k + (q >> 1)) * W + i + (q & 1))];
        if (b >= 0) { const float l = __nexa_g3_tr_basin_level(*T, b, w); lv = l > lv ? l : lv; }
    }
    if (lv > g) *dep = lv - g;
    return 1;
}

// The water's level over (px, pz) at wetness w, or far down where none
// stands.
static float __nexa_g3_tr_level(float px, float pz, float w) {
    int i, k; float fu, fv;
    const __nexa_G3Terr* T = __nexa_g3_tr_find(px, pz, 1, &i, &k, &fu, &fv);
    if (!T) return -1e30f;
    const int W = T->nx + 1;
    float lv = -1e30f;
    for (int q = 0; q < 4; q++) {
        const int b = T->basin[(size_t)((k + (q >> 1)) * W + i + (q & 1))];
        if (b >= 0) { const float l = __nexa_g3_tr_basin_level(*T, b, w); lv = l > lv ? l : lv; }
    }
    return lv > __nexa_g3_tr_lerp(*T, T->H, i, k, fu, fv) ? lv : -1e30f;
}

// The standing water within reach of (ex, ez) at wetness w, as triangles:
// a flat sheet over each cell any of whose corners is under its hollow's
// level, at that level -- where the ground rises through it the ground
// hides it. Kept as x, y, z, depth a corner.
static void __nexa_g3_tr_sheets(float ex, float ez, float reach, float w, std::vector<float>& out) {
    out.clear();
    for (const __nexa_G3Terr& T : __nexa_g3_terrs) {
        if (!T.seen || T.floor_.empty()) continue;
        const int W = T.nx + 1;
        int i0 = (int)((ex - reach - T.x0) / T.cw), i1 = (int)((ex + reach - T.x0) / T.cw) + 1;
        int k0 = (int)((ez - reach - T.z0) / T.cd), k1 = (int)((ez + reach - T.z0) / T.cd) + 1;
        i0 = i0 < 0 ? 0 : i0; k0 = k0 < 0 ? 0 : k0;
        i1 = i1 > T.nx ? T.nx : i1; k1 = k1 > T.nz ? T.nz : k1;
        for (int k = k0; k < k1; k++) for (int i = i0; i < i1; i++) {
            float lv = -1e30f;
            for (int q = 0; q < 4; q++) {
                const int b = T.basin[(size_t)((k + (q >> 1)) * W + i + (q & 1))];
                if (b >= 0) { const float l = __nexa_g3_tr_basin_level(T, b, w); lv = l > lv ? l : lv; }
            }
            if (lv < -1e29f) continue;
            float lo = 1e30f;
            for (int q = 0; q < 4; q++) { const float g = T.H[(size_t)((k + (q >> 1)) * W + i + (q & 1))]; lo = g < lo ? g : lo; }
            if (lv <= lo + 0.005f) continue;
            const float x0 = T.x0 + (float)i * T.cw, z0 = T.z0 + (float)k * T.cd;
            const float mx = x0 + 0.5f * T.cw - ex, mz = z0 + 0.5f * T.cd - ez;
            if (mx * mx + mz * mz > reach * reach) continue;
            const int ii[6] = { i, i, i + 1, i + 1, i, i + 1 }, kk[6] = { k, k + 1, k, k, k + 1, k + 1 };
            for (int c = 0; c < 6; c++) {
                out.push_back(T.x0 + (float)ii[c] * T.cw);
                out.push_back(lv);
                out.push_back(T.z0 + (float)kk[c] * T.cd);
                out.push_back(lv - T.H[(size_t)(kk[c] * W + ii[c])]);
            }
        }
    }
}
)NEXA_TR";
}
