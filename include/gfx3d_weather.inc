// gfx3d.weather(kind[, amount]) and gfx3d.wind(x, z): the sky's state, worked
// into the frame by gfx3d.clear and gfx3d.present.
//
// Weather is two things here, as it is to an eye:
//
//   the light   An overcast sky is a dim, grey, flat one. The sun's colour
//               goes toward grey and down to a fifth of itself under full
//               cloud; the ambient level rises toward half, since a cloud
//               lights everything from everywhere; the colour gfx3d.clear
//               paints the sky goes to a grey of about its own brightness;
//               and the far distance closes in as fog of that same grey, so
//               the horizon is lost in the sky the way it is in rain. A storm
//               darkens all of it further and lights it again, for a fraction
//               of a second at a time, with lightning: a bolt in the distance
//               and the whole scene flashing blue-white two or three times.
//
//   the air     Rain is a few thousand streaks: each drop falls at about nine
//               metres a second and is seen for a camera's exposure, so it is
//               a short line pointing the way it moves -- down, and slanted
//               by gfx3d.wind -- bright at its head and fading up its tail,
//               and added to what is behind it rather than painted over it,
//               which is what light caught by a falling drop does. Snow is
//               flakes, a few centimetres across, falling at a metre a second
//               and swaying as they drift with the wind. Both fill a box
//               around the camera that moves with it, but the drops in it
//               are fixed to the world, so walking through rain walks past
//               drops rather than carrying them along. They fade with
//               distance, as the fog fades everything else.
//
// The program's own light, ambient level and fog stay its own: weather is
// worked out from them every frame, and a gfx3d.light, ambient or fog call
// between frames changes what it starts from. A change of weather takes a
// few seconds to arrive, as weather does -- except the first, which a program
// sets before its first frame and expects to see from the start.
//
// Drawn on every renderer through the shared vertex batch, which a program
// that calls gfx3d.weather can draw additively: each renderer gets that
// blend (a pipeline of its own on Vulkan), with the depth test on and depth
// writes off, so drops pass behind walls but never hide one another.
inline void gfx3dApplyWeather(std::string& s) {
    auto put = [&](const std::string& from, const std::string& to) {
        const size_t at = s.find(from);
        if (at != std::string::npos) s.replace(at, from.size(), to);
    };

    // WebGL's hand-written list of the calls it makes.
    put("void glDisableVertexAttribArray(__nexa_GLuint);\n}\n#endif\n",
        "void glDisableVertexAttribArray(__nexa_GLuint);\nvoid glDepthMask(unsigned char);\n}\n#endif\n");

    // Vulkan: make_pipe learns an additive blend (2) that leaves depth
    // unwritten, and the device keeps two pipelines of it, lines and
    // triangles, made and dropped with the others.
    put("    ds.sType = 25; ds.test = depth ? 1u : 0u; ds.write = depth ? 1u : 0u; ds.cmp = 1; ds.maxB = 1.0f;\n",
        "    ds.sType = 25; ds.test = depth ? 1u : 0u; ds.write = (depth && blend != 2) ? 1u : 0u; ds.cmp = 1; ds.maxB = 1.0f;\n");
    put("    ba.en = blend ? 1u : 0u; ba.srcC = 6; ba.dstC = 7; ba.srcA = 6; ba.dstA = 7; ba.mask = 0xF;\n",
        "    ba.en = blend ? 1u : 0u; ba.srcC = 6; ba.dstC = 7; ba.srcA = 6; ba.dstA = 7; ba.mask = 0xF;\n"
        "    if (blend == 2) { ba.srcC = 1; ba.dstC = 1; ba.srcA = 0; ba.dstA = 1; }\n");
    put("    uint64_t pipeTri = 0, pipeTwo = 0, pipeLine = 0, pipeOv = 0;\n",
        "    uint64_t pipeTri = 0, pipeTwo = 0, pipeLine = 0, pipeOv = 0;\n"
        "    uint64_t pipeAddLine = 0, pipeAddTri = 0;  // gfx3d.weather: added, not painted\n"
        "    int addOn = 0;\n");
    put("    if (!make_pipe(d, d.shVs, d.shFs, 1, 0, 1, 0, d.pass, 24, 0, d.layout, &d.pipeLine)) return 0;\n",
        "    if (!make_pipe(d, d.shVs, d.shFs, 1, 0, 1, 0, d.pass, 24, 0, d.layout, &d.pipeLine)) return 0;\n"
        "    if (d.pipeAddLine) { d.DestroyPipeline(d.device, d.pipeAddLine, nullptr); d.pipeAddLine = 0; }\n"
        "    if (d.pipeAddTri) { d.DestroyPipeline(d.device, d.pipeAddTri, nullptr); d.pipeAddTri = 0; }\n"
        "    make_pipe(d, d.shVs, d.shFs, 1, 0, 1, 2, d.pass, 24, 0, d.layout, &d.pipeAddLine);\n"
        "    make_pipe(d, d.shVs, d.shFs, 3, 0, 1, 2, d.pass, 24, 0, d.layout, &d.pipeAddTri);\n");
    put("    if (d.pipeLine && d.DestroyPipeline) d.DestroyPipeline(d.device, d.pipeLine, nullptr);\n",
        "    if (d.pipeLine && d.DestroyPipeline) d.DestroyPipeline(d.device, d.pipeLine, nullptr);\n"
        "    if (d.pipeAddLine && d.DestroyPipeline) d.DestroyPipeline(d.device, d.pipeAddLine, nullptr);\n"
        "    if (d.pipeAddTri && d.DestroyPipeline) d.DestroyPipeline(d.device, d.pipeAddTri, nullptr);\n");
    {
        // Every draw() the embed has (one per shader configuration).
        const std::string fn = "inline void draw(const float* xyzrgb, int nvert, int lines, int twoSided, const float* mvp) {";
        const std::string bind = "    d.CmdBindPipeline(d.cmd, 0, pipe);\n";
        size_t at = 0;
        while ((at = s.find(fn, at)) != std::string::npos) {
            const size_t b = s.find(bind, at);
            if (b == std::string::npos) break;
            const std::string add = "    if (d.addOn && d.pipeAddLine && d.pipeAddTri) pipe = lines ? d.pipeAddLine : d.pipeAddTri;\n";
            s.insert(b, add);
            at = b + add.size() + bind.size();
        }
    }

    // The weather itself, ahead of gfx3d.clear, which is where each frame's
    // sky is worked out.
    put("static void __nexa_gfx3d_clear(int r, int g, int b) {\n",
        R"NEXA_WX(struct __nexa_G3Wx {
    int set = 0;           // a gfx3d.weather call has been made
    int framed = 0;        // a frame has been drawn since
    // Where the weather is going (want) and where it is (now), each 0..1.
    float want[5] = {}, now[5] = {};   // rain, snow, cloud, mist, storm
    float wind_x = 1.5f, wind_z = 0.5f;
    double last_ms = 0.0;
    float t = 0.0f;
    // The program's own light, ambient and fog, and what weather last made
    // of them: a value that differs from the second was set by the program.
    int base = 0;
    float b_lr = 1, b_lg = 1, b_lb = 1, b_amb = 0.34f;
    float e_lr = 1, e_lg = 1, e_lb = 1, e_amb = 0.34f;
    int b_fog = 0, e_fog = 0;
    float b_fr = 1, b_fg = 1, b_fb = 1, b_fs = 0, b_fe = 1;
    float e_fr = 1, e_fg = 1, e_fb = 1, e_fs = 0, e_fe = 1;
    float sky[3] = {0.5f, 0.5f, 0.5f};  // this frame's sky, 0..1
    float fog_end = 0.0f;               // 0: no weather fog
    // Lightning: when the next strike is due, how far into one we are, and
    // where its bolt stands.
    float strike_in = 6.0f, strike_t = -1.0f, flash = 0.0f;
    float bolt[40 * 3];
    int bolt_n = 0;
    unsigned seed = 0x9E3779B9u;
};
static __nexa_G3Wx __nexa_g3_wx;

static float __nexa_g3_wx_rand(void) {
    unsigned& s = __nexa_g3_wx.seed;
    s ^= s << 13; s ^= s >> 17; s ^= s << 5;
    return (float)(s & 0xFFFFFFu) / 16777216.0f;
}

// A fixed pseudo-random number in 0..1 for drop i and channel k.
static float __nexa_g3_wx_hash(unsigned i, unsigned k) {
    unsigned h = i * 0x9E3779B1u ^ (k + 0x7F4A7C15u) * 0x85EBCA77u;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    return (float)(h & 0xFFFFFFu) / 16777216.0f;
}

static float __nexa_g3_wx_wrap(float v, float size) {
    float m = std::fmod(v, size);
    return m < 0.0f ? m + size : m;
}

// gfx3d.weather(kind, amount): amount 0..255 scales the kind's strength.
static int __nexa_gfx3d_weather(const std::string& kind, double amount) {
    float a = amount < 0.0 ? 1.0f : (float)(amount / 255.0);
    if (a < 0.0f) a = 0.0f;
    if (a > 1.0f) a = 1.0f;
    float w[5] = {0, 0, 0, 0, 0};
    if (kind == "clear") {
        w[2] = 0.0f;
    } else if (kind == "cloudy") {
        w[2] = 0.65f * a; w[3] = 0.12f * a;
    } else if (kind == "rain") {
        w[0] = a; w[2] = 0.55f + 0.4f * a; w[3] = 0.15f + 0.4f * a;
    } else if (kind == "storm") {
        w[0] = 0.6f + 0.4f * a; w[2] = 1.0f; w[3] = 0.35f + 0.3f * a; w[4] = a;
    } else if (kind == "snow") {
        w[1] = a; w[2] = 0.5f + 0.3f * a; w[3] = 0.2f + 0.45f * a;
    } else if (kind == "fog") {
        w[2] = 0.85f * a; w[3] = a;
    } else {
        return 0;
    }
    __nexa_G3Wx& x = __nexa_g3_wx;
    for (int i = 0; i < 5; i++) {
        x.want[i] = w[i];
        // The first weather a program sets is there from its first frame.
        if (!x.framed) x.now[i] = w[i];
    }
    x.set = 1;
    return 1;
}

// gfx3d.wind(x, z): metres a second, along the ground.
static int __nexa_gfx3d_wind(double wx, double wz) {
    __nexa_g3_wx.wind_x = (float)wx;
    __nexa_g3_wx.wind_z = (float)wz;
    return 1;
}

static void __nexa_g3_wx_bolt(void) {
    __nexa_G3Wx& x = __nexa_g3_wx;
    const float ang = __nexa_g3_wx_rand() * 6.2831853f;
    float reach = __nexa_g3.zfar * 0.7f;
    if (reach > 160.0f) reach = 160.0f;
    const float dist = reach * (0.55f + 0.4f * __nexa_g3_wx_rand());
    float px = __nexa_g3.eye[0] + std::cos(ang) * dist;
    float pz = __nexa_g3.eye[2] + std::sin(ang) * dist;
    float py = __nexa_g3.eye[1] + dist * 0.55f;
    const float ground = __nexa_g3.eye[1] - 2.0f;
    const int n = 22;
    x.bolt_n = 0;
    for (int i = 0; i <= n && x.bolt_n < 40; i++) {
        x.bolt[x.bolt_n * 3] = px; x.bolt[x.bolt_n * 3 + 1] = py; x.bolt[x.bolt_n * 3 + 2] = pz;
        x.bolt_n++;
        const float step = (py - ground) / (float)(n - i > 0 ? n - i : 1);
        py -= step;
        px += (__nexa_g3_wx_rand() - 0.5f) * step * 1.4f;
        pz += (__nexa_g3_wx_rand() - 0.5f) * step * 1.4f;
    }
}

// Once a frame, from gfx3d.clear: move the weather on, work out the light,
// ambient level, fog and sky it makes of the program's own, and hand the
// sky's colour back for the clear.
static void __nexa_g3_wx_frame(int* r, int* g, int* b) {
    __nexa_G3Wx& x = __nexa_g3_wx;
    if (!x.set) return;
    const double ms = __nexa_g3_now_ms();
    float dt = x.last_ms > 0.0 ? (float)((ms - x.last_ms) / 1000.0) : 0.0f;
    if (dt > 0.25f) dt = 0.25f;
    if (dt < 0.0f) dt = 0.0f;
    x.last_ms = ms;
    x.t += dt;
    x.framed = 1;
    // A few seconds to arrive, and then exactly there: a light that is still
    // creeping would have every mesh lit again every frame.
    const float k = 1.0f - std::exp(-dt / 2.5f);
    for (int i = 0; i < 5; i++) {
        x.now[i] += (x.want[i] - x.now[i]) * k;
        if (std::fabs(x.want[i] - x.now[i]) < 0.004f) x.now[i] = x.want[i];
    }
    const float rain = x.now[0], snow = x.now[1], cloud = x.now[2], mist = x.now[3], storm = x.now[4];

    // What the program set since the last frame is what weather starts from.
    if (!x.base || __nexa_g3_lr != x.e_lr || __nexa_g3_lg != x.e_lg || __nexa_g3_lb != x.e_lb) {
        x.b_lr = __nexa_g3_lr; x.b_lg = __nexa_g3_lg; x.b_lb = __nexa_g3_lb;
    }
    if (!x.base || __nexa_g3_ambient != x.e_amb) x.b_amb = __nexa_g3_ambient;
    if (!x.base || __nexa_g3_fog_on != x.e_fog || __nexa_g3_fog_r != x.e_fr || __nexa_g3_fog_g != x.e_fg ||
        __nexa_g3_fog_b != x.e_fb || __nexa_g3_fog_start != x.e_fs || __nexa_g3_fog_end != x.e_fe) {
        x.b_fog = __nexa_g3_fog_on;
        x.b_fr = __nexa_g3_fog_r; x.b_fg = __nexa_g3_fog_g; x.b_fb = __nexa_g3_fog_b;
        x.b_fs = __nexa_g3_fog_start; x.b_fe = __nexa_g3_fog_end;
    }
    x.base = 1;

    // Lightning, while there is a storm: a strike every few seconds, each two
    // or three flashes in a third of a second.
    x.flash = 0.0f;
    if (storm > 0.05f) {
        x.strike_in -= dt * storm;
        if (x.strike_in <= 0.0f && x.strike_t < 0.0f) {
            x.strike_t = 0.0f;
            x.strike_in = 3.5f + 9.0f * __nexa_g3_wx_rand();
            __nexa_g3_wx_bolt();
        }
        if (x.strike_t >= 0.0f) {
            const float st = x.strike_t;
            const float p1 = std::exp(-st / 0.04f);
            const float p2 = st > 0.11f ? std::exp(-(st - 0.11f) / 0.05f) : 0.0f;
            const float p3 = st > 0.24f ? 0.7f * std::exp(-(st - 0.24f) / 0.08f) : 0.0f;
            x.flash = (p1 > p2 ? (p1 > p3 ? p1 : p3) : (p2 > p3 ? p2 : p3)) * storm;
            x.strike_t += dt;
            if (x.strike_t > 0.6f) { x.strike_t = -1.0f; x.bolt_n = 0; }
        }
    }
    const float f = x.flash;

    // The sun: toward grey, and down, under cloud; blue-white in a flash.
    const float lum = 0.3f * x.b_lr + 0.59f * x.b_lg + 0.11f * x.b_lb;
    const float dim = 1.0f - 0.8f * cloud - 0.1f * storm;
    float lr = (x.b_lr + (lum - x.b_lr) * 0.7f * cloud) * dim;
    float lg = (x.b_lg + (lum - x.b_lg) * 0.7f * cloud) * dim;
    float lb = (x.b_lb + (lum - x.b_lb) * 0.7f * cloud) * dim;
    lr += (0.80f - lr) * f; lg += (0.86f - lg) * f; lb += (1.0f - lb) * f;
    // The sky's light, everywhere at once: flatter under cloud, darker in a
    // storm, nearly all of it in a flash.
    float amb = x.b_amb + (0.52f - x.b_amb) * 0.85f * cloud;
    amb *= 1.0f - 0.35f * storm - 0.08f * rain;
    amb += (0.92f - amb) * 0.85f * f;
    __nexa_g3_lr = lr; __nexa_g3_lg = lg; __nexa_g3_lb = lb;
    __nexa_g3_ambient = amb;
    x.e_lr = lr; x.e_lg = lg; x.e_lb = lb; x.e_amb = amb;

    // The sky: a grey about as bright as it was, lower in rain and storm,
    // paler in snow.
    float sr = (float)*r / 255.0f, sg = (float)*g / 255.0f, sb = (float)*b / 255.0f;
    float sl = 0.3f * sr + 0.59f * sg + 0.11f * sb;
    sl = sl < 0.28f ? 0.28f : (sl > 0.85f ? 0.85f : sl);
    float grey = sl * (1.0f - 0.5f * storm - 0.18f * rain + 0.12f * snow) + 0.18f * mist * (1.0f - storm);
    if (grey > 0.9f) grey = 0.9f;
    sr += (grey * 0.92f - sr) * cloud;
    sg += (grey * 0.95f - sg) * cloud;
    sb += (grey * 1.00f - sb) * cloud;
    sr += (0.78f - sr) * 0.75f * f; sg += (0.82f - sg) * 0.75f * f; sb += (0.95f - sb) * 0.75f * f;
    x.sky[0] = sr; x.sky[1] = sg; x.sky[2] = sb;
    *r = (int)(sr * 255.0f + 0.5f); *g = (int)(sg * 255.0f + 0.5f); *b = (int)(sb * 255.0f + 0.5f);

    // How far one can see: from as far as the camera reaches, in clear air,
    // to fifteen metres in thick fog or snow. The program's own fog stays
    // if it is the nearer.
    x.fog_end = 0.0f;
    if (mist > 0.01f) {
        const float zf = __nexa_g3.zfar;
        const float m = mist > 1.0f ? 1.0f : mist;
        float end = zf * (1.0f - m) * (1.0f - m) * (1.0f - m) + 15.0f + 50.0f * (1.0f - m);
        if (end > zf) end = zf;
        float start = end * (0.05f + 0.15f * (1.0f - m));
        float fr = sr, fg = sg, fb = sb;
        if (x.b_fog && x.b_fe < end) { end = x.b_fe; start = x.b_fs; fr = x.b_fr; fg = x.b_fg; fb = x.b_fb; }
        __nexa_g3_fog_on = 1;
        __nexa_g3_fog_r = fr; __nexa_g3_fog_g = fg; __nexa_g3_fog_b = fb;
        __nexa_g3_fog_start = start; __nexa_g3_fog_end = end;
        x.fog_end = end;
    } else {
        __nexa_g3_fog_on = x.b_fog;
        __nexa_g3_fog_r = x.b_fr; __nexa_g3_fog_g = x.b_fg; __nexa_g3_fog_b = x.b_fb;
        __nexa_g3_fog_start = x.b_fs; __nexa_g3_fog_end = x.b_fe;
        if (x.b_fog) x.fog_end = x.b_fe;
    }
    x.e_fog = __nexa_g3_fog_on;
    x.e_fr = __nexa_g3_fog_r; x.e_fg = __nexa_g3_fog_g; x.e_fb = __nexa_g3_fog_b;
    x.e_fs = __nexa_g3_fog_start; x.e_fe = __nexa_g3_fog_end;
}

// The batch drawn added to the frame and leaving depth as it was, or back.
static void __nexa_g3_wx_blend(int on) {
#if defined(NEXA_WASM)
    if (on) { glEnable(NEXA_GL_BLEND); glBlendFunc(1u, 1u); glDepthMask(0); }
    else { glDisable(NEXA_GL_BLEND); glDepthMask(1); }
#else
#if defined(_WIN32)
    if (__nexa_g3.vulkan) { nexa_vk14::detail::dev().addOn = on; return; }
#endif
    typedef void (NEXA_GLAPI *NxaDepthMask)(unsigned char);
    static NxaDepthMask depthMask = (NxaDepthMask)__nexa_g3_sym("glDepthMask");
    if (!__nexa_gl.Enable || !__nexa_gl.Disable || !__nexa_gl.BlendFunc) return;
    if (on) { __nexa_gl.Enable(NEXA_GL_BLEND); __nexa_gl.BlendFunc(1u, 1u); if (depthMask) depthMask(0); }
    else { __nexa_gl.Disable(NEXA_GL_BLEND); if (depthMask) depthMask(1); }
#endif
}

// From gfx3d.present, over the finished scene: the rain or snow, and a bolt.
static void __nexa_g3_wx_draw(void) {
    __nexa_G3Wx& x = __nexa_g3_wx;
    if (!x.set) return;
    const float rain = x.now[0], snow = x.now[1];
    if (rain < 0.01f && snow < 0.01f && x.bolt_n == 0) return;
    const int saved_xf = __nexa_g3.xf_id;
    const int saved_fog = __nexa_g3_fog_on;
    __nexa_g3.xf_id = 1;      // drops are in the world, not in the program's turn
    __nexa_g3_fog_on = 0;     // fog would add its colour; drops fade below instead
    __nexa_g3_wx_blend(1);
    const float ex = __nexa_g3.eye[0], ey = __nexa_g3.eye[1], ez = __nexa_g3.eye[2];
    const float H = 16.0f, S = 2.0f * H, below = 6.0f, SY = 22.0f;
    const float reach = x.fog_end > 0.0f && x.fog_end < 30.0f ? x.fog_end : 30.0f;
    // How bright a drop is: the light of the sky around it.
    const float lit = 0.35f * (x.sky[0] + x.sky[1] + x.sky[2]) / 3.0f + 0.65f * __nexa_g3_ambient;
    const float flash = 1.0f + 3.0f * x.flash;

    if (rain >= 0.01f) {
        const int n = (int)(7000.0f * rain);
        const float wx = x.wind_x * (1.0f + 0.35f * x.now[4] * std::sin(x.t * 0.7f));
        const float wz = x.wind_z;
        __nexa_g3_batch_begin_lines();
        for (int i = 0; i < n; i++) {
            const float speed = 8.0f + 2.5f * __nexa_g3_wx_hash((unsigned)i, 3);
            const float vx = wx, vz = wz, vy = -speed;
            const float px = ex - H + __nexa_g3_wx_wrap(__nexa_g3_wx_hash((unsigned)i, 0) * S + vx * x.t - (ex - H), S);
            const float pz = ez - H + __nexa_g3_wx_wrap(__nexa_g3_wx_hash((unsigned)i, 1) * S + vz * x.t - (ez - H), S);
            const float py = ey - below + __nexa_g3_wx_wrap(__nexa_g3_wx_hash((unsigned)i, 2) * SY + vy * x.t - (ey - below), SY);
            const float dx = px - ex, dy = py - ey, dz = pz - ez;
            const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
            float a = 1.0f - d / reach;
            if (a <= 0.0f) continue;
            // Seen for about a thirtieth of a second: that is the streak.
            const float ex_t = 0.03f + 0.015f * __nexa_g3_wx_hash((unsigned)i, 4);
            const float c = 255.0f * a * (0.10f + 0.22f * lit) * flash * (0.6f + 0.4f * __nexa_g3_wx_hash((unsigned)i, 5));
            __nexa_g3_batch_vert(px, py, pz, c * 0.92f, c * 0.96f, c);
            __nexa_g3_batch_vert(px - vx * ex_t, py - vy * ex_t, pz - vz * ex_t, 0.0f, 0.0f, 0.0f);
        }
        __nexa_g3_batch_end();
    }

    if (snow >= 0.01f) {
        const int n = (int)(5000.0f * snow);
        const float* v = __nexa_g3.view;
        const float rx = v[0], ry = v[4], rz = v[8], ux = v[1], uy = v[5], uz = v[9];
        __nexa_g3_batch_begin(1);
        for (int i = 0; i < n; i++) {
            const float fall = 0.7f + 0.6f * __nexa_g3_wx_hash((unsigned)i, 3);
            const float ph = 6.2831853f * __nexa_g3_wx_hash((unsigned)i, 4);
            const float vx = x.wind_x * 0.8f, vz = x.wind_z * 0.8f;
            const float sway = 0.35f;
            float px = ex - H + __nexa_g3_wx_wrap(__nexa_g3_wx_hash((unsigned)i, 0) * S + vx * x.t - (ex - H), S);
            float pz = ez - H + __nexa_g3_wx_wrap(__nexa_g3_wx_hash((unsigned)i, 1) * S + vz * x.t - (ez - H), S);
            const float py = ey - below + __nexa_g3_wx_wrap(__nexa_g3_wx_hash((unsigned)i, 2) * SY - fall * x.t - (ey - below), SY);
            px += sway * std::sin(x.t * (0.9f + 0.6f * fall) + ph);
            pz += sway * std::cos(x.t * (0.7f + 0.5f * fall) + ph * 1.3f);
            const float dx = px - ex, dy = py - ey, dz = pz - ez;
            const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
            float a = 1.0f - d / reach;
            if (a <= 0.0f || d < 0.3f) continue;
            // A soft round flake: a hexagon facing the camera, its light at
            // the centre and none at the rim, so it is a blur, not a tile.
            const float sz = 0.02f + 0.03f * __nexa_g3_wx_hash((unsigned)i, 5);
            const float c = 255.0f * a * (0.45f + 0.7f * lit) * flash;
            static const float hx[7] = { 1.0f, 0.5f, -0.5f, -1.0f, -0.5f, 0.5f, 1.0f };
            static const float hy[7] = { 0.0f, 0.866f, 0.866f, 0.0f, -0.866f, -0.866f, 0.0f };
            for (int k = 0; k < 6; k++) {
                __nexa_g3_batch_vert(px, py, pz, c, c, c);
                __nexa_g3_batch_vert(px + (rx * hx[k] + ux * hy[k]) * sz, py + (ry * hx[k] + uy * hy[k]) * sz,
                                     pz + (rz * hx[k] + uz * hy[k]) * sz, 0.0f, 0.0f, 0.0f);
                __nexa_g3_batch_vert(px + (rx * hx[k + 1] + ux * hy[k + 1]) * sz, py + (ry * hx[k + 1] + uy * hy[k + 1]) * sz,
                                     pz + (rz * hx[k + 1] + uz * hy[k + 1]) * sz, 0.0f, 0.0f, 0.0f);
            }
        }
        __nexa_g3_batch_end();
    }

    if (x.bolt_n > 1 && x.flash > 0.02f) {
        const float c = 255.0f * x.flash;
        __nexa_g3_batch_begin_lines();
        for (int i = 0; i + 1 < x.bolt_n; i++) {
            const float* p = x.bolt + i * 3;
            const float* q = p + 3;
            for (int k = 0; k < 3; k++) {
                const float o = (float)(k - 1) * 0.12f;
                __nexa_g3_batch_vert(p[0] + o, p[1], p[2] + o, c * 0.85f, c * 0.9f, c);
                __nexa_g3_batch_vert(q[0] + o, q[1], q[2] + o, c * 0.85f, c * 0.9f, c);
            }
        }
        __nexa_g3_batch_end();
    }

    __nexa_g3_wx_blend(0);
    __nexa_g3_fog_on = saved_fog;
    __nexa_g3.xf_id = saved_xf;
}

static void __nexa_gfx3d_clear(int r, int g, int b) {
)NEXA_WX");

    put("    if (b < 0) b = 0; if (b > 255) b = 255;\n"
        "    // Vulkan is Windows's alone,",
        "    if (b < 0) b = 0; if (b > 255) b = 255;\n"
        "    __nexa_g3_wx_frame(&r, &g, &b);\n"
        "    // Vulkan is Windows's alone,");

    put("static void __nexa_gfx3d_present(void) {\n"
        "    if (!__nexa_g3.ready) return;\n",
        "static void __nexa_gfx3d_present(void) {\n"
        "    if (!__nexa_g3.ready) return;\n"
        "    __nexa_g3_wx_draw();\n");
}
