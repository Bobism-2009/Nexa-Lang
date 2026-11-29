// gfx3d.weather(kind[, amount]) and gfx3d.wind(x, z): the sky's state, worked
// into the frame by gfx3d.clear and gfx3d.present.
//
// Weather is the world changing, not something laid over it:
//
//   the sky     A dome around the camera, the program's clear colour
//               overhead and paler toward the horizon, with cloud on a layer
//               above the world seen in perspective -- crowded toward the
//               horizon, drifting with the wind, lit on top and grey beneath
//               -- scattered under a clear sky and closing into one low grey
//               ceiling as the weather comes in. The sun glows through the
//               air around it and shows as a disc where the cloud lets it
//               through. In fog the sky is not seen, and at the horizon it is
//               always the colour the ground fades into.
//
//   the light   Under cloud the sun goes grey and down to a fifth, the
//               ambient level rises toward half (a cloud lights everything
//               from everywhere), shadows all but vanish, and the distance
//               closes in as fog of the sky's grey. A storm darkens all of it
//               and lights it again with lightning: a bolt in the distance,
//               the clouds lit from within, the scene flashing.
//
//   the ground  Every shape drawn is noted, and from the upward faces among
//               them a height map of the half-metres around the camera: what
//               is under something is sheltered. Rain soaks what it reaches
//               in a few seconds -- stone darkens, the low places of flat
//               ground pool, and wet surfaces show the sky, the more the
//               more glancing the view, and a glint of the sun -- and dries
//               in a minute once it stops. Snow settles on what faces up,
//               in patches and then all over, in half a minute, and melts in
//               two, wetting what it lay on. This is a layer over the shapes,
//               cut fine near the camera, multiplied into the frame and then
//               added to it; cut again only when what it lies on has moved,
//               the camera has gone a metre and a half or the wet or snow
//               has changed.
//
//   the air     Rain is thousands of streaks, each the path a drop falls in
//               a camera's exposure, slanted by the wind and added to what is
//               behind it; it stops at whatever is over it and splashes where
//               it lands. Snow is soft flakes falling at a metre a second,
//               swaying, drifting and settling. Both fill a box around the
//               camera that follows it, fixed to the world.
//
inline void gfx3dApplyWeather(std::string& s, bool terrain) {
    auto put = [&](const std::string& from, const std::string& to) {
        const size_t at = s.find(from);
        if (at != std::string::npos) s.replace(at, from.size(), to);
    };

    // WebGL's hand-written list of the calls it makes.
    put("void glDisableVertexAttribArray(__nexa_GLuint);\n}\n#endif\n",
        "void glDisableVertexAttribArray(__nexa_GLuint);\nvoid glDepthMask(unsigned char);\n"
        "void glDepthFunc(__nexa_GLenum);\nvoid glPolygonOffset(float, float);\n}\n#endif\n");

    // Vulkan: make_pipe learns two blends that leave depth unwritten -- added
    // (2) for drops and sheen, multiplied (3) for darkening -- passing at
    // equal depth and, for triangles, drawn a hair nearer, so a layer laid
    // over a surface wins against the surface it is laid on. The device keeps
    // three pipelines of them, made and dropped with the others.
    put("    rs.sType = 23; rs.cull = cull; rs.lineWidth = 1.0f;\n",
        "    rs.sType = 23; rs.cull = cull; rs.lineWidth = 1.0f;\n"
        "    if (blend >= 2 && topology == 3) { rs.biasEn = 1; rs.bconst = -2.0f; rs.bslope = -1.5f; }\n");
    put("    ds.sType = 25; ds.test = depth ? 1u : 0u; ds.write = depth ? 1u : 0u; ds.cmp = 1; ds.maxB = 1.0f;\n",
        "    ds.sType = 25; ds.test = depth ? 1u : 0u; ds.write = (depth && blend < 2) ? 1u : 0u; ds.cmp = blend >= 2 ? 3u : 1u; ds.maxB = 1.0f;\n");
    put("    ba.en = blend ? 1u : 0u; ba.srcC = 6; ba.dstC = 7; ba.srcA = 6; ba.dstA = 7; ba.mask = 0xF;\n",
        "    ba.en = blend ? 1u : 0u; ba.srcC = 6; ba.dstC = 7; ba.srcA = 6; ba.dstA = 7; ba.mask = 0xF;\n"
        "    if (blend == 2) { ba.srcC = 1; ba.dstC = 1; ba.srcA = 0; ba.dstA = 1; }\n"
        "    if (blend == 3) { ba.srcC = 4; ba.dstC = 0; ba.srcA = 0; ba.dstA = 1; }\n");
    put("    uint64_t pipeTri = 0, pipeTwo = 0, pipeLine = 0, pipeOv = 0;\n",
        "    uint64_t pipeTri = 0, pipeTwo = 0, pipeLine = 0, pipeOv = 0;\n"
        "    uint64_t pipeAddLine = 0, pipeAddTri = 0, pipeMulTri = 0;  // gfx3d.weather's layers\n"
        "    int addOn = 0;  // 1 added, 2 multiplied\n");
    put("    if (!make_pipe(d, d.shVs, d.shFs, 1, 0, 1, 0, d.pass, 24, 0, d.layout, &d.pipeLine)) return 0;\n",
        "    if (!make_pipe(d, d.shVs, d.shFs, 1, 0, 1, 0, d.pass, 24, 0, d.layout, &d.pipeLine)) return 0;\n"
        "    if (d.pipeAddLine) { d.DestroyPipeline(d.device, d.pipeAddLine, nullptr); d.pipeAddLine = 0; }\n"
        "    if (d.pipeAddTri) { d.DestroyPipeline(d.device, d.pipeAddTri, nullptr); d.pipeAddTri = 0; }\n"
        "    if (d.pipeMulTri) { d.DestroyPipeline(d.device, d.pipeMulTri, nullptr); d.pipeMulTri = 0; }\n"
        "    make_pipe(d, d.shVs, d.shFs, 1, 0, 1, 2, d.pass, 24, 0, d.layout, &d.pipeAddLine);\n"
        "    make_pipe(d, d.shVs, d.shFs, 3, 0, 1, 2, d.pass, 24, 0, d.layout, &d.pipeAddTri);\n"
        "    make_pipe(d, d.shVs, d.shFs, 3, 0, 1, 3, d.pass, 24, 0, d.layout, &d.pipeMulTri);\n");
    put("    if (d.pipeLine && d.DestroyPipeline) d.DestroyPipeline(d.device, d.pipeLine, nullptr);\n",
        "    if (d.pipeLine && d.DestroyPipeline) d.DestroyPipeline(d.device, d.pipeLine, nullptr);\n"
        "    if (d.pipeAddLine && d.DestroyPipeline) d.DestroyPipeline(d.device, d.pipeAddLine, nullptr);\n"
        "    if (d.pipeAddTri && d.DestroyPipeline) d.DestroyPipeline(d.device, d.pipeAddTri, nullptr);\n"
        "    if (d.pipeMulTri && d.DestroyPipeline) d.DestroyPipeline(d.device, d.pipeMulTri, nullptr);\n");
    {
        // Every draw() the embed has (one per shader configuration).
        const std::string fn = "inline void draw(const float* xyzrgb, int nvert, int lines, int twoSided, const float* mvp) {";
        const std::string bind = "    d.CmdBindPipeline(d.cmd, 0, pipe);\n";
        size_t at = 0;
        while ((at = s.find(fn, at)) != std::string::npos) {
            const size_t b = s.find(bind, at);
            if (b == std::string::npos) break;
            const std::string add =
                "    if (d.addOn == 1 && d.pipeAddLine && d.pipeAddTri) pipe = lines ? d.pipeAddLine : d.pipeAddTri;\n"
                "    if (d.addOn == 2 && d.pipeMulTri && !lines) pipe = d.pipeMulTri;\n";
            s.insert(b, add);
            at = b + add.size() + bind.size();
        }
    }

    // Every shape drawn is noted, with where it was drawn: the weather lays
    // its water and snow over them, and finds from them where the sky is
    // open. Before the two draws that end in a matrix.
    put("// Draws m scaled by (sx, sy, sz) and moved to (tx, ty, tz), inside whatever\n",
        "static void __nexa_g3_wx_note(const __nexa_G3Mesh& m, const float* M);\n\n"
        "// Draws m scaled by (sx, sy, sz) and moved to (tx, ty, tz), inside whatever\n");
    put("    return __nexa_g3_mesh_submit(m, __nexa_g3_mesh_colors(m, r, g, b, nullptr), M);\n",
        "    __nexa_g3_wx_note(m, M);\n"
        "    return __nexa_g3_mesh_submit(m, __nexa_g3_mesh_colors(m, r, g, b, nullptr), M);\n");
    put("    return __nexa_g3_mesh_submit(m, __nexa_g3_mesh_colors(m, r, g, b, nm), M);\n",
        "    __nexa_g3_wx_note(m, M);\n"
        "    return __nexa_g3_mesh_submit(m, __nexa_g3_mesh_colors(m, r, g, b, nm), M);\n");
    const bool shadow = s.find("static int __nexa_g3_shadow_on = 0;") != std::string::npos;
    const std::string shadowOn = shadow ? "__nexa_g3_shadow_on" : "0";
    // Under cloud a shadow is barely one: what it takes away is the sun's
    // part of the light, and there is little sun. Its darkness is worked out
    // each frame as the ambient level over all of the light -- 0.42 with the
    // default light, the constant it replaces -- and the weather's own layers
    // are drawn without a shadow, which the surface under them already has.
    const std::string haveOff = shadow ? "const int saved_have = __nexa_g3_shadow_have; __nexa_g3_shadow_have = 0;" : "";
    const std::string haveOn = shadow ? "__nexa_g3_shadow_have = saved_have;" : "";
    if (shadow) {
        auto all = [&](const std::string& from, const std::string& to) {
            size_t at = 0;
            while ((at = s.find(from, at)) != std::string::npos) { s.replace(at, from.size(), to); at += to.size(); }
        };
        put("static int __nexa_g3_shadow_on = 0;\n",
            "static float __nexa_g3_wx_shdark = 0.42f;\n"
            "static int __nexa_g3_wx_u_shd = -1;\n"
            "static int __nexa_g3_shadow_on = 0;\n");
        all("mix(1.0, 0.42, w)", "mix(1.0, uShDark, w)");
        all("\"uniform float uShadowOn;\\n\"\n", "\"uniform float uShadowOn;\\n\"\n    \"uniform float uShDark;\\n\"\n");
        put("        \"uniform float uLine;\\n\"\n", "        \"uniform float uLine;\\n\"\n        \"uniform float uShDark;\\n\"\n");
        // Its place in each program, and its value at each binding.
        put("        __nexa_g3_shadow_u_line = loc(__nexa_g3_shadow_recv, \"uLine\");\n",
            "        __nexa_g3_shadow_u_line = loc(__nexa_g3_shadow_recv, \"uLine\");\n"
            "        __nexa_g3_wx_u_shd = loc(__nexa_g3_shadow_recv, \"uShDark\");\n");
        put("        if (u1f && __nexa_g3_shadow_u_line >= 0) u1f(__nexa_g3_shadow_u_line, __nexa_g3_shadow_lines ? 1.0f : 0.0f);\n",
            "        if (u1f && __nexa_g3_shadow_u_line >= 0) u1f(__nexa_g3_shadow_u_line, __nexa_g3_shadow_lines ? 1.0f : 0.0f);\n"
            "        if (u1f && __nexa_g3_wx_u_shd >= 0) u1f(__nexa_g3_wx_u_shd, __nexa_g3_wx_shdark);\n");
        put("    __nexa_g33_u_shadowOn = __nexa_g33.GetUniformLocation(__nexa_g33_prog, \"uShadowOn\");\n",
            "    __nexa_g33_u_shadowOn = __nexa_g33.GetUniformLocation(__nexa_g33_prog, \"uShadowOn\");\n"
            "    __nexa_g33_u_shdark = __nexa_g33.GetUniformLocation(__nexa_g33_prog, \"uShDark\");\n");
        put("static __nexa_GLint __nexa_g33_u_mvp = -1;\n",
            "static __nexa_GLint __nexa_g33_u_mvp = -1;\n"
            "static __nexa_GLint __nexa_g33_u_shdark = -1;\n");
        put("    __nexa_g33.Uniform1f(__nexa_g33_u_shadowOn, on);\n",
            "    __nexa_g33.Uniform1f(__nexa_g33_u_shadowOn, on);\n"
            "    if (__nexa_g33_u_shdark >= 0) __nexa_g33.Uniform1f(__nexa_g33_u_shdark, __nexa_g3_wx_shdark);\n");
        put("    __nexa_g3_u_shadowOn = glGetUniformLocation(__nexa_g3_prog, \"uShadowOn\");\n",
            "    __nexa_g3_u_shadowOn = glGetUniformLocation(__nexa_g3_prog, \"uShadowOn\");\n"
            "    __nexa_g3_u_shdark = glGetUniformLocation(__nexa_g3_prog, \"uShDark\");\n");
        put("static __nexa_GLint  __nexa_g3_u_mvp = -1;\n",
            "static __nexa_GLint  __nexa_g3_u_mvp = -1;\n"
            "static __nexa_GLint  __nexa_g3_u_shdark = -1;\n");
        put("    glUniform1f(__nexa_g3_u_shadowOn, on);\n",
            "    glUniform1f(__nexa_g3_u_shadowOn, on);\n"
            "    if (__nexa_g3_u_shdark >= 0) glUniform1f(__nexa_g3_u_shdark, __nexa_g3_wx_shdark);\n");
    }

    // The weather itself, ahead of gfx3d.clear, which is where each frame's
    // sky is worked out.
    std::string wx = R"NEXA_WX(struct __nexa_G3Wx {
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
    // The sky the program asked gfx3d.clear for, before weather greyed it.
    float own_sky[3] = {0.5f, 0.6f, 0.8f};
    // How wet the world is and how much snow lies on it, 0..1: these follow
    // the weather slowly -- stone soaks in a few seconds of rain and dries in
    // a minute, snow settles in half a minute and melts in two.
    float wet = 0.0f, cover = 0.0f;
    // The shapes drawn this frame and where, and the triangles of them in
    // the world.
    struct Rec { const __nexa_G3Mesh* m; float M[16]; };
    std::vector<Rec> recs;
    std::vector<float> tris;   // per triangle: three corners, then its normal
    // How high the topmost upward surface is over each half-metre of ground
    // around the camera: what rain stops at, and what shelters what is under.
    float grid[64 * 64];
    float grid_x = 0.0f, grid_z = 0.0f;   // its corner
    float grid_y = 0.0f;                  // the metre the camera was in
    unsigned sig = 0;                     // what it was made from
    int grid_ok = 0;
    std::vector<float> lay;    // the surface layer's corners (see __nexa_g3_wx_corner)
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
    // And the world as that weather has left it: wet from the rain that has
    // been falling, white with the snow.
    if (!x.framed) {
        x.wet = w[0] > 0.05f ? 0.85f : 0.0f;
        x.cover = w[1] > 0.05f ? 0.15f + 0.8f * w[1] : 0.0f;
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
    x.recs.clear();
    x.own_sky[0] = (float)*r / 255.0f; x.own_sky[1] = (float)*g / 255.0f; x.own_sky[2] = (float)*b / 255.0f;
    // The world follows the weather, slowly: it soaks in rain and dries
    // after, and snow settles while it falls and melts, wetting what it lay
    // on, once it stops.
    if (rain > 0.05f) x.wet += dt * (0.04f + 0.16f * rain);
    else x.wet -= dt * (0.01f + 0.015f * (1.0f - cloud));
    if (snow > 0.05f) x.cover += dt * 0.035f * snow;
    else if (x.cover > 0.0f) {
        const float melt = dt * (0.006f + 0.03f * rain + 0.01f * (1.0f - cloud));
        x.cover -= melt;
        x.wet += melt * 0.8f;
    }
    x.wet = x.wet < 0.0f ? 0.0f : (x.wet > 1.0f ? 1.0f : x.wet);
    x.cover = x.cover < 0.0f ? 0.0f : (x.cover > 1.0f ? 1.0f : x.cover);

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
    {
        const float sun = (1.0f - amb) * 0.7f * (0.3f * lr + 0.59f * lg + 0.11f * lb);
        float d_ = amb / (amb + sun > 1e-4f ? amb + sun : 1e-4f);
        d_ = d_ < 0.3f ? 0.3f : (d_ > 1.0f ? 1.0f : d_);
        @SHDARK@
    }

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

// How the batch is laid on the frame: 0 painted as always, 1 added to it,
// 2 multiplying it. Layers are drawn without writing depth, passing where
// they are level with what is there, and triangles a hair nearer than the
// surface they lie on.
static void __nexa_g3_wx_blend(int mode) {
#if defined(NEXA_WASM)
    if (mode) {
        glEnable(NEXA_GL_BLEND);
        if (mode == 1) glBlendFunc(1u, 1u); else glBlendFunc(0x0306u, 0u);
        glDepthMask(0);
        glDepthFunc(0x0203u);
        glEnable(0x8037u);
        glPolygonOffset(-1.0f, -2.0f);
    } else {
        glDisable(NEXA_GL_BLEND);
        glDepthMask(1);
        glDepthFunc(0x0201u);
        glDisable(0x8037u);
    }
#else
#if defined(_WIN32)
    if (__nexa_g3.vulkan) { nexa_vk14::detail::dev().addOn = mode; return; }
#endif
    typedef void (NEXA_GLAPI *NxaDepthMask)(unsigned char);
    typedef void (NEXA_GLAPI *NxaDepthFunc)(unsigned int);
    typedef void (NEXA_GLAPI *NxaOffset)(float, float);
    static NxaDepthMask depthMask = (NxaDepthMask)__nexa_g3_sym("glDepthMask");
    static NxaDepthFunc depthFunc = (NxaDepthFunc)__nexa_g3_sym("glDepthFunc");
    static NxaOffset offset = (NxaOffset)__nexa_g3_sym("glPolygonOffset");
    if (!__nexa_gl.Enable || !__nexa_gl.Disable || !__nexa_gl.BlendFunc) return;
    if (mode) {
        __nexa_gl.Enable(NEXA_GL_BLEND);
        if (mode == 1) __nexa_gl.BlendFunc(1u, 1u); else __nexa_gl.BlendFunc(0x0306u, 0u);
        if (depthMask) depthMask(0);
        if (depthFunc) depthFunc(0x0203u);
        if (offset) { __nexa_gl.Enable(0x8037u); offset(-1.0f, -2.0f); }
    } else {
        __nexa_gl.Disable(NEXA_GL_BLEND);
        if (depthMask) depthMask(1);
        if (depthFunc) depthFunc(0x0201u);
        __nexa_gl.Disable(0x8037u);
    }
#endif
}

// A shape about to be drawn, and where: kept for the layer and the shelter.
static void __nexa_g3_wx_note(const __nexa_G3Mesh& m, const float* M) {
    __nexa_G3Wx& x = __nexa_g3_wx;
    if (!x.set || @SHADOW@) return;
    if (m.pos.size() < 9 || m.pos.size() > 3 * @TR_MAXV@ || x.recs.size() >= 4096) return;
    __nexa_G3Wx::Rec r;
    r.m = &m;
    for (int i = 0; i < 16; i++) r.M[i] = M[i];
    x.recs.push_back(r);
}

// Smooth value noise on the plane, 0..1, and a few octaves of it.
static float __nexa_g3_wx_vnoise(float px, float pz) {
    const float fx = std::floor(px), fz = std::floor(pz);
    const int ix = (int)fx, iz = (int)fz;
    float u = px - fx, v = pz - fz;
    u = u * u * (3.0f - 2.0f * u);
    v = v * v * (3.0f - 2.0f * v);
    const float a = __nexa_g3_wx_hash((unsigned)(ix * 73856093) ^ (unsigned)(iz * 19349663), 11);
    const float b = __nexa_g3_wx_hash((unsigned)((ix + 1) * 73856093) ^ (unsigned)(iz * 19349663), 11);
    const float c = __nexa_g3_wx_hash((unsigned)(ix * 73856093) ^ (unsigned)((iz + 1) * 19349663), 11);
    const float d = __nexa_g3_wx_hash((unsigned)((ix + 1) * 73856093) ^ (unsigned)((iz + 1) * 19349663), 11);
    return a + (b - a) * u + (c - a) * v + (a - b - c + d) * u * v;
}
static float __nexa_g3_wx_fbm(float px, float pz, int oct) {
    float sum = 0.0f, amp = 0.5f, norm = 0.0f;
    for (int i = 0; i < oct; i++) {
        sum += amp * __nexa_g3_wx_vnoise(px, pz);
        norm += amp;
        px = px * 2.03f + 17.1f;
        pz = pz * 2.03f - 9.7f;
        amp *= 0.5f;
    }
    return sum / norm;
}

// The clear sky's colour looking up at elevation e (-1..1): the program's
// colour overhead, paler toward the horizon where the air is thickest, and
// the haze below it. Under cloud, the weather's grey.
static void __nexa_g3_wx_skyat(float e, float* c) {
    const __nexa_G3Wx& x = __nexa_g3_wx;
    const float cloud = x.now[2];
    const float* o = x.own_sky;
    float zen[3], hor[3];
    for (int i = 0; i < 3; i++) {
        zen[i] = o[i] * 0.82f;
        hor[i] = o[i] + (0.95f - o[i]) * 0.5f;
        zen[i] += (x.sky[i] * 0.9f - zen[i]) * cloud;
        hor[i] += (x.sky[i] - hor[i]) * (0.6f + 0.4f * cloud);
    }
    float k = e <= 0.0f ? 0.0f : (e >= 0.55f ? 1.0f : e / 0.55f);
    k = 1.0f - (1.0f - k) * (1.0f - k);
    for (int i = 0; i < 3; i++) c[i] = hor[i] + (zen[i] - hor[i]) * k;
}

// The sky, from gfx3d.clear: a dome around the camera, coloured overhead to
// horizon, with cloud. Its clouds are a layer above the world, seen in
// perspective -- crowded toward the horizon and drifting with the wind --
// light on top where the sun reaches them and grey beneath, thin and
// scattered under a clear sky, closing up into one grey ceiling as the
// weather comes in, dark and low in a storm and lit from within by its
// lightning. And the sun, behind whatever cloud is in front of it.
static void __nexa_g3_wx_sky(void) {
    __nexa_G3Wx& x = __nexa_g3_wx;
    if (!x.set || @SHADOW@) return;
    const float cloud = x.now[2], storm = x.now[4], mist = x.now[3];
    const float ex = __nexa_g3.eye[0], ey = __nexa_g3.eye[1], ez = __nexa_g3.eye[2];
    float R = __nexa_g3.zfar * 0.9f;
    if (R > 900.0f) R = 900.0f;
    const int AZ = 72, EL = 22;
    const int saved_xf = __nexa_g3.xf_id, saved_fog = __nexa_g3_fog_on;
    __nexa_g3.xf_id = 1;
    @HAVE_OFF@
    // The light, as it falls on the clouds.
    float L[3] = { __nexa_g3_lx, __nexa_g3_ly, __nexa_g3_lz };
    const float ll = std::sqrt(L[0] * L[0] + L[1] * L[1] + L[2] * L[2]);
    if (ll > 1e-6f) { L[0] /= ll; L[1] /= ll; L[2] /= ll; }
    const float cover = 0.34f + 0.66f * cloud;
    const float drift_x = x.wind_x * x.t * 0.0025f + 3.0f, drift_z = x.wind_z * x.t * 0.0025f + 7.0f;
    static float col[(72 + 1) * (22 + 1) * 3];
    static float dir[(72 + 1) * (22 + 1) * 3];
    for (int j = 0; j <= EL; j++) {
        // Rings bunched toward the horizon, where the clouds are.
        const float t = (float)j / (float)EL;
        const float e = -0.12f + 1.12f * t * t;
        const float ce = std::sqrt(1.0f - (e > 1.0f ? 1.0f : e * e));
        for (int i = 0; i <= AZ; i++) {
            const float a = 6.2831853f * (float)i / (float)AZ;
            const float dx = std::cos(a) * ce, dy = e, dz = std::sin(a) * ce;
            float* d = dir + (j * (AZ + 1) + i) * 3;
            d[0] = dx; d[1] = dy; d[2] = dz;
            float c[3];
            __nexa_g3_wx_skyat(e, c);
            // The sun's glow in the air around it.
            const float sd = dx * L[0] + dy * L[1] + dz * L[2];
            if (sd > 0.0f) {
                const float glow = (0.35f * std::pow(sd, 6.0f) + 0.25f * std::pow(sd, 40.0f)) * (1.0f - 0.85f * cloud);
                c[0] += glow * __nexa_g3_lr; c[1] += glow * __nexa_g3_lg; c[2] += glow * __nexa_g3_lb * 0.9f;
            }
            if (e > 0.0f) {
                // Where the line of sight meets the cloud layer.
                const float h = 1.0f / (e + 0.06f);
                const float px = dx * h * 0.9f + drift_x, pz = dz * h * 0.9f + drift_z;
                const float n = __nexa_g3_wx_fbm(px, pz, 4);
                float dens = (n - (1.0f - cover)) / 0.22f;
                dens = dens < 0.0f ? 0.0f : (dens > 1.0f ? 1.0f : dens);
                dens = dens * dens * (3.0f - 2.0f * dens);
                // Thinning into the haze at the horizon.
                const float fade = e > 0.18f ? 1.0f : e / 0.18f;
                dens *= fade * (1.0f - 0.5f * mist * (1.0f - e));
                // Lit on top by the sun and the sky, grey beneath; the
                // thicker the cloud the darker its base.
                const float n2 = __nexa_g3_wx_fbm(px + 0.37f, pz + 0.21f, 2);
                const float top = 0.55f + 0.45f * (n2 * 0.6f + 0.4f * (sd > 0.0f ? sd : 0.0f));
                float lit = (0.92f - 0.42f * cloud - 0.38f * storm) * top;
                lit += 0.9f * x.flash * (0.5f + 0.5f * n2);
                const float cr = lit * (0.88f + 0.12f * __nexa_g3_lr), cg = lit * (0.9f + 0.1f * __nexa_g3_lg), cb = lit * (0.95f + 0.05f * __nexa_g3_lb);
                c[0] += (cr - c[0]) * dens; c[1] += (cg - c[1]) * dens; c[2] += (cb - c[2]) * dens;
            }
            // The air between: in fog the sky is not seen at all, and at the
            // horizon it is always the colour the ground fades into.
            if (__nexa_g3_fog_on) {
                const float m = mist > 1.0f ? 1.0f : mist;
                float k = m * std::sqrt(m) * (1.0f - 0.3f * (e > 0.0f ? e : 0.0f));
                const float hz = e <= 0.0f ? 1.0f : (e >= 0.22f ? 0.0f : 1.0f - e / 0.22f);
                k = k + (1.0f - k) * hz * hz * 0.95f;
                c[0] += (__nexa_g3_fog_r - c[0]) * k;
                c[1] += (__nexa_g3_fog_g - c[1]) * k;
                c[2] += (__nexa_g3_fog_b - c[2]) * k;
            }
            float* o = col + (j * (AZ + 1) + i) * 3;
            o[0] = c[0] * 255.0f; o[1] = c[1] * 255.0f; o[2] = c[2] * 255.0f;
        }
    }
    __nexa_g3_fog_on = 0;
    __nexa_g3_batch_begin(1);
    for (int j = 0; j < EL; j++) {
        for (int i = 0; i < AZ; i++) {
            const int q[4] = { j * (AZ + 1) + i, j * (AZ + 1) + i + 1, (j + 1) * (AZ + 1) + i + 1, (j + 1) * (AZ + 1) + i };
            const int o[6] = { 0, 1, 2, 0, 2, 3 };
            for (int k = 0; k < 6; k++) {
                const float* d = dir + q[o[k]] * 3;
                const float* c = col + q[o[k]] * 3;
                __nexa_g3_batch_vert(ex + d[0] * R, ey + d[1] * R, ez + d[2] * R, c[0], c[1], c[2]);
            }
        }
    }
    __nexa_g3_batch_end();
    // The sun's disc, where the cloud in front of it lets it through.
    if (L[1] > -0.05f) {
        const float h = 1.0f / ((L[1] > 0.0f ? L[1] : 0.0f) + 0.06f);
        const float n = __nexa_g3_wx_fbm(L[0] * h * 0.9f + drift_x, L[2] * h * 0.9f + drift_z, 5);
        float dens = (n - (1.0f - cover)) / 0.22f;
        dens = dens < 0.0f ? 0.0f : (dens > 1.0f ? 1.0f : dens);
        const float through = (1.0f - dens) * (1.0f - cloud * 0.9f);
        if (through > 0.02f) {
            float ux = -L[2], uz = L[0], uy = 0.0f;
            float ul = std::sqrt(ux * ux + uz * uz);
            if (ul < 1e-5f) { ux = 1.0f; uz = 0.0f; ul = 1.0f; }
            ux /= ul; uz /= ul;
            const float vx = L[1] * uz - L[2] * uy, vy = L[2] * ux - L[0] * uz, vz = L[0] * uy - L[1] * ux;
            const float cx = ex + L[0] * R * 0.98f, cy = ey + L[1] * R * 0.98f, cz = ez + L[2] * R * 0.98f;
            const float rad = R * 0.014f;
            __nexa_g3_wx_blend(1);
            __nexa_g3_batch_begin(1);
            for (int ring = 0; ring < 2; ring++) {
                const float rr = ring ? rad * 3.5f : rad;
                const float c = 255.0f * through * (ring ? 0.25f : 1.0f);
                for (int k = 0; k < 16; k++) {
                    const float a0 = 6.2831853f * (float)k / 16.0f, a1 = 6.2831853f * (float)(k + 1) / 16.0f;
                    __nexa_g3_batch_vert(cx, cy, cz, c * __nexa_g3_lr, c * __nexa_g3_lg, c * __nexa_g3_lb * 0.95f);
                    __nexa_g3_batch_vert(cx + (ux * std::cos(a0) + vx * std::sin(a0)) * rr, cy + (uy * std::cos(a0) + vy * std::sin(a0)) * rr,
                                         cz + (uz * std::cos(a0) + vz * std::sin(a0)) * rr, ring ? 0.0f : c, ring ? 0.0f : c, ring ? 0.0f : c * 0.9f);
                    __nexa_g3_batch_vert(cx + (ux * std::cos(a1) + vx * std::sin(a1)) * rr, cy + (uy * std::cos(a1) + vy * std::sin(a1)) * rr,
                                         cz + (uz * std::cos(a1) + vz * std::sin(a1)) * rr, ring ? 0.0f : c, ring ? 0.0f : c, ring ? 0.0f : c * 0.9f);
                }
            }
            __nexa_g3_batch_end();
            __nexa_g3_wx_blend(0);
        }
    }
    __nexa_g3_fog_on = saved_fog;
    __nexa_g3.xf_id = saved_xf;
    @HAVE_ON@
}

// The height of the topmost upward surface over (px, pz), or a long way
// down where none was drawn or it is off the grid.
static float __nexa_g3_wx_top(float px, float pz) {
    const __nexa_G3Wx& x = __nexa_g3_wx;
    if (!x.grid_ok) return -1e30f;
    const int i = (int)std::floor((px - x.grid_x) * 2.0f), k = (int)std::floor((pz - x.grid_z) * 2.0f);
    if (i < 0 || k < 0 || i >= 64 || k >= 64) return -1e30f;
    return x.grid[k * 64 + i];
}

// The shapes of the frame, in the world, and the height map of their tops.
static void __nexa_g3_wx_world(void) {
    __nexa_G3Wx& x = __nexa_g3_wx;
    const float ex = __nexa_g3.eye[0], ez = __nexa_g3.eye[2];
    // What was drawn, and where, as one number: the same shapes in the same
    // places as last frame, with the camera in the same metre, leave the
    // triangles and the map as they were.
    unsigned sig = 2166136261u;
    for (const __nexa_G3Wx::Rec& r : x.recs) {
        unsigned w[17];
        std::memcpy(w, r.M, sizeof(r.M));
        const size_t pm = (size_t)r.m;
        w[16] = (unsigned)pm ^ (unsigned)(pm >> 16);
        for (int k = 0; k < 17; k++) { sig ^= w[k]; sig *= 16777619u; }
    }
    const float ey1 = std::floor(__nexa_g3.eye[1]);
    if (x.grid_ok && sig == x.sig && std::floor(ex) - 16.0f == x.grid_x && std::floor(ez) - 16.0f == x.grid_z && ey1 == x.grid_y) return;
    x.sig = sig;
    x.grid_y = ey1;
    x.tris.clear();
    x.grid_x = std::floor(ex) - 16.0f;
    x.grid_z = std::floor(ez) - 16.0f;
    for (int i = 0; i < 64 * 64; i++) x.grid[i] = -1e30f;
    x.grid_ok = 1;
    @TR_FRAME@
    for (const __nexa_G3Wx::Rec& r : x.recs) {
        @TR_SEEN@
        const float* M = r.M;
        const std::vector<float>& P = r.m->pos;
        const float det = M[0] * (M[5] * M[10] - M[6] * M[9]) - M[4] * (M[1] * M[10] - M[2] * M[9]) + M[8] * (M[1] * M[6] - M[2] * M[5]);
        for (size_t t = 0; t + 8 < P.size(); t += 9) {
            float w[9];
            for (int k = 0; k < 3; k++) {
                const float* p = P.data() + t + k * 3;
                w[k * 3]     = M[0] * p[0] + M[4] * p[1] + M[8] * p[2] + M[12];
                w[k * 3 + 1] = M[1] * p[0] + M[5] * p[1] + M[9] * p[2] + M[13];
                w[k * 3 + 2] = M[2] * p[0] + M[6] * p[1] + M[10] * p[2] + M[14];
            }
            if (det < 0.0f) for (int k = 0; k < 3; k++) { const float s = w[3 + k]; w[3 + k] = w[6 + k]; w[6 + k] = s; }
            const float ux = w[3] - w[0], uy = w[4] - w[1], uz = w[5] - w[2];
            const float vx = w[6] - w[0], vy = w[7] - w[1], vz = w[8] - w[2];
            float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
            const float nl = std::sqrt(nx * nx + ny * ny + nz * nz);
            if (nl < 1e-9f) continue;
            nx /= nl; ny /= nl; nz /= nl;
            for (int k = 0; k < 9; k++) x.tris.push_back(w[k]);
            x.tris.push_back(nx); x.tris.push_back(ny); x.tris.push_back(nz);
            if (ny < 0.3f) continue;
            // An upward face: its height over each cell it covers.
            float mnx = w[0], mxx = w[0], mnz = w[2], mxz = w[2];
            for (int k = 1; k < 3; k++) {
                mnx = w[k * 3] < mnx ? w[k * 3] : mnx; mxx = w[k * 3] > mxx ? w[k * 3] : mxx;
                mnz = w[k * 3 + 2] < mnz ? w[k * 3 + 2] : mnz; mxz = w[k * 3 + 2] > mxz ? w[k * 3 + 2] : mxz;
            }
            int i0 = (int)std::floor((mnx - x.grid_x) * 2.0f), i1 = (int)std::floor((mxx - x.grid_x) * 2.0f);
            int k0 = (int)std::floor((mnz - x.grid_z) * 2.0f), k1 = (int)std::floor((mxz - x.grid_z) * 2.0f);
            if (i1 < 0 || k1 < 0 || i0 > 63 || k0 > 63) continue;
            i0 = i0 < 0 ? 0 : i0; k0 = k0 < 0 ? 0 : k0; i1 = i1 > 63 ? 63 : i1; k1 = k1 > 63 ? 63 : k1;
            const float d = (w[3] - w[0]) * (w[8] - w[2]) - (w[6] - w[0]) * (w[5] - w[2]);
            if (std::fabs(d) < 1e-9f) continue;
            for (int k = k0; k <= k1; k++) {
                for (int i = i0; i <= i1; i++) {
                    const float cx = x.grid_x + ((float)i + 0.5f) * 0.5f, cz = x.grid_z + ((float)k + 0.5f) * 0.5f;
                    const float b1 = ((cx - w[0]) * (w[8] - w[2]) - (w[6] - w[0]) * (cz - w[2])) / d;
                    const float b2 = ((w[3] - w[0]) * (cz - w[2]) - (cx - w[0]) * (w[5] - w[2])) / d;
                    if (b1 < -0.02f || b2 < -0.02f || b1 + b2 > 1.04f) continue;
                    const float y = w[1] + b1 * (w[4] - w[1]) + b2 * (w[7] - w[1]);
                    float& g = x.grid[k * 64 + i];
                    if (y > g) g = y;
                }
            }
        }
    }
    @RL_GRID@
}

// One corner of the surface layer, the part of it that does not depend on
// where it is seen from: whether the sky reaches it, how wet it is, whether
// standing water lies there, how much snow, and the light the snow takes.
// Kept as: x, y, z, nx, ny, nz, wet, pool, snow, snow light r, g, b.
static void __nexa_g3_wx_corner(float px, float py, float pz, float nx, float ny, float nz) {
    __nexa_G3Wx& x = __nexa_g3_wx;
    // Under something: no rain reaches it and no snow lies on it. Under on
    // every side, so the edge of a pillar does not shade the ground by it.
    float open = 0.0f;
    for (int k = 0; k < 4 && open == 0.0f; k++) {
        const float ox = (k & 1) ? 0.3f : -0.3f, oz = (k & 2) ? 0.3f : -0.3f;
        if (__nexa_g3_wx_top(px + ox, pz + oz) <= py + 0.08f) open = 1.0f;
    }
    const float up = ny;
    const float n1 = __nexa_g3_wx_fbm(px * 0.33f, pz * 0.33f, 3);
    @TR_CORNER@
    // Snow, on what faces up: patches first, then all of it.
    float snow = 0.0f;
    if (x.cover > 0.0f && up > 0.3f) {
        const float s = up < 0.75f ? (up - 0.3f) / 0.45f : 1.0f;
        float pat = (x.cover * 1.45f - (1.0f - n1@TR_SNOW@) * 0.85f) * 3.0f;
        pat = pat < 0.0f ? 0.0f : (pat > 1.0f ? 1.0f : pat);
        snow = s * pat * open;
    }
    // Wet: everything the rain reaches, flat ground the most; and in the low
    // places of flat ground, standing water.
    const float wetness = x.wet * open * (1.0f - snow);
    const float wet = wetness * (0.6f + 0.4f * (up > 0.0f ? up : 0.0f))@TR_WET@;
    float pool = 0.0f;
    if (up > 0.93f && wetness > 0.25f) {
        pool = (n1 - (0.8f - 0.14f * wetness)) / 0.05f;
        pool = pool < 0.0f ? 0.0f : (pool > 1.0f ? 1.0f : pool);
        pool *= (wetness - 0.25f) / 0.75f;
    }
    @TR_POOL@
    // Snow takes the light as a white surface does, a little blue in shade.
    float L[3] = { __nexa_g3_lx, __nexa_g3_ly, __nexa_g3_lz };
    const float ll = std::sqrt(L[0] * L[0] + L[1] * L[1] + L[2] * L[2]);
    if (ll > 1e-6f) { L[0] /= ll; L[1] /= ll; L[2] /= ll; }
    const float ndl = nx * L[0] + ny * L[1] + nz * L[2];
    const float amb = __nexa_g3_ambient;
    const float sun = (1.0f - amb) * (ndl > 0.0f ? ndl : 0.0f) * 0.6f;
    const float sb = 0.62f + 0.5f * amb;
    const float v[12] = { px, py, pz, nx, ny, nz, wet, pool, snow,
                          snow * (sb * 0.93f + sun * __nexa_g3_lr),
                          snow * (sb * 0.96f + sun * __nexa_g3_lg),
                          snow * (sb * 1.00f + sun * __nexa_g3_lb) };
    for (int k = 0; k < 12; k++) x.lay.push_back(v[k]);
}

// Cuts a triangle down until its corners are close enough together for the
// layer's patches, puddles and reflections to show, finer near the camera.
static void __nexa_g3_wx_cut(const float* a, const float* b, const float* c, const float* n, float reach, float least, int depth) {
    __nexa_G3Wx& x = __nexa_g3_wx;
    if (x.lay.size() > 12 * @TR_MAXL@) return;
    const float ex = __nexa_g3.eye[0], ey = __nexa_g3.eye[1], ez = __nexa_g3.eye[2];
    const float ab = (a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]);
    const float bc = (b[0] - c[0]) * (b[0] - c[0]) + (b[1] - c[1]) * (b[1] - c[1]) + (b[2] - c[2]) * (b[2] - c[2]);
    const float ca = (c[0] - a[0]) * (c[0] - a[0]) + (c[1] - a[1]) * (c[1] - a[1]) + (c[2] - a[2]) * (c[2] - a[2]);
    const float mx = (a[0] + b[0] + c[0]) / 3.0f - ex, my = (a[1] + b[1] + c[1]) / 3.0f - ey, mz = (a[2] + b[2] + c[2]) / 3.0f - ez;
    const float dc = std::sqrt(mx * mx + my * my + mz * mz);
    const float longest = std::sqrt(ab > bc ? (ab > ca ? ab : ca) : (bc > ca ? bc : ca));
    if (dc - longest > reach) return;   // nowhere near
    float want = dc * 0.1f;
    want = want < least ? least : want;
    if (longest > want && depth < 14) {
        float m[3];
        if (ab >= bc && ab >= ca) {
            for (int k = 0; k < 3; k++) m[k] = 0.5f * (a[k] + b[k]);
            __nexa_g3_wx_cut(a, m, c, n, reach, least, depth + 1);
            __nexa_g3_wx_cut(m, b, c, n, reach, least, depth + 1);
        } else if (bc >= ca) {
            for (int k = 0; k < 3; k++) m[k] = 0.5f * (b[k] + c[k]);
            __nexa_g3_wx_cut(a, b, m, n, reach, least, depth + 1);
            __nexa_g3_wx_cut(a, m, c, n, reach, least, depth + 1);
        } else {
            for (int k = 0; k < 3; k++) m[k] = 0.5f * (c[k] + a[k]);
            __nexa_g3_wx_cut(a, b, m, n, reach, least, depth + 1);
            __nexa_g3_wx_cut(m, b, c, n, reach, least, depth + 1);
        }
        return;
    }
    __nexa_g3_wx_corner(a[0], a[1], a[2], n[0], n[1], n[2]);
    __nexa_g3_wx_corner(b[0], b[1], b[2], n[0], n[1], n[2]);
    __nexa_g3_wx_corner(c[0], c[1], c[2], n[0], n[1], n[2]);
}

// The world's surfaces as the weather has left them: a layer over every
// shape near the camera, multiplied in (wet stone is darker, snow hides what
// is under it) and then added (the sky in the water, the sun's glint, the
// snow's own white). Cut and worked out again only when what it lies on has
// moved, the camera has gone a metre and a half, or the wet, the snow or the
// light has changed; between, each frame only works out what depends on
// where it is seen from.
static void __nexa_g3_wx_layer(float reach) {
    __nexa_G3Wx& x = __nexa_g3_wx;
    if (x.wet < 0.01f && x.cover < 0.01f) return;
    const float ex = __nexa_g3.eye[0], ey = __nexa_g3.eye[1], ez = __nexa_g3.eye[2];
    // What the layer lies on, as one number (worked out by the world).
    const unsigned sig = x.sig;
    static unsigned last_sig = 0;
    static float last_eye[3] = { 1e30f, 0.0f, 0.0f };
    static float last_wet = -1.0f, last_cover = -1.0f, last_amb = -1.0f, last_lr = -1.0f, last_reach = -1.0f;
    const float mdx = ex - last_eye[0], mdy = ey - last_eye[1], mdz = ez - last_eye[2];
    if (sig != last_sig || mdx * mdx + mdy * mdy + mdz * mdz > 2.25f || std::fabs(x.wet - last_wet) > 0.03f ||
        std::fabs(x.cover - last_cover) > 0.02f ||
        (x.cover > 0.01f && x.flash < 0.01f && (std::fabs(__nexa_g3_ambient - last_amb) > 0.02f || std::fabs(__nexa_g3_lr - last_lr) > 0.03f)) ||
        std::fabs(reach - last_reach) > 2.0f) {
        last_sig = sig;
        last_eye[0] = ex; last_eye[1] = ey; last_eye[2] = ez;
        last_wet = x.wet; last_cover = x.cover; last_amb = __nexa_g3_ambient; last_lr = __nexa_g3_lr; last_reach = reach;
        x.lay.clear();
        const float* T = x.tris.data();
        const size_t n = x.tris.size() / 12;
        for (size_t t = 0; t < n; t++) {
            const float* w = T + t * 12;
            // A face turned from where the camera is cannot be seen from
            // anywhere near it. Only what faces up carries pools and snow,
            // which need fine pieces; a wall only darkens.
            if ((ex - w[0]) * w[9] + (ey - w[1]) * w[10] + (ez - w[2]) * w[11] <= 0.0f) continue;
            __nexa_g3_wx_cut(w, w + 3, w + 6, w + 9, reach + 3.0f, w[10] > 0.5f ? 0.8f : 6.0f, 0);
        }
    }
    const size_t nv = x.lay.size() / 12;
    if (!nv) return;
    // Its colours: worked out again when the layer was, or once the camera
    // has stepped a quarter of a metre -- what a reflection or a glint shows
    // depends on where the eye is, not where it looks -- or the light has
    // flickered. Kept as one batch corner a pass: x, y, z, r, g, b.
    static std::vector<float> mulv, addv;
    static float shade_eye[3] = { 1e30f, 0.0f, 0.0f };
    static float shade_flash = -1.0f, shade_lr = -1.0f;
    static size_t shade_n = (size_t)-1;
    static const float* shade_of = nullptr;
    const float sdx = ex - shade_eye[0], sdy = ey - shade_eye[1], sdz = ez - shade_eye[2];
    if (shade_n != nv || shade_of != x.lay.data() || sdx * sdx + sdy * sdy + sdz * sdz > 0.0625f ||
        std::fabs(x.flash - shade_flash) > 0.03f || std::fabs(__nexa_g3_lr - shade_lr) > 0.01f) {
        shade_n = nv; shade_of = x.lay.data();
        shade_eye[0] = ex; shade_eye[1] = ey; shade_eye[2] = ez;
        shade_flash = x.flash; shade_lr = __nexa_g3_lr;
        mulv.clear(); addv.clear();
        float L[3] = { __nexa_g3_lx, __nexa_g3_ly, __nexa_g3_lz };
        const float ll = std::sqrt(L[0] * L[0] + L[1] * L[1] + L[2] * L[2]);
        if (ll > 1e-6f) { L[0] /= ll; L[1] /= ll; L[2] /= ll; }
        for (size_t t = 0; t + 2 < nv; t += 3) {
            const float* v0 = x.lay.data() + t * 12;
            // Faces turned away are not seen.
            if ((ex - v0[0]) * v0[3] + (ey - v0[1]) * v0[4] + (ez - v0[2]) * v0[5] <= 0.0f) continue;
            // A piece that would change nothing -- faded out toward the
            // layer's reach, or dry -- is left out.
            float tm[18], ta[18];
            float change = 0.0f;
            for (int k = 0; k < 3; k++) {
                const float* v = v0 + k * 12;
                float vx = ex - v[0], vy = ey - v[1], vz = ez - v[2];
                const float d = std::sqrt(vx * vx + vy * vy + vz * vz);
                if (d > 1e-6f) { vx /= d; vy /= d; vz /= d; }
                float fa = 1.0f - d / reach;
                fa = fa < 0.0f ? 0.0f : (fa > 1.0f ? 1.0f : fa);
                fa = fa * fa * (3.0f - 2.0f * fa);
                const float wet = v[6], pool = v[7], snow = v[8];
                float mul = (1.0f - 0.46f * wet) * (1.0f - 0.35f * pool) * (1.0f - 0.85f * snow);
                mul = 1.0f + (mul - 1.0f) * fa;
                // What a wet surface shows: the sky reflected, the more so the
                // more glancing the view (Fresnel), a still pool most of all;
                // and a glint of the sun.
                float add[3] = { v[9], v[10], v[11] };
                if (wet > 0.0f || pool > 0.0f) {
                    const float cosv = v[3] * vx + v[4] * vy + v[5] * vz;
                    const float cv = 1.0f - (cosv > 0.0f ? cosv : 0.0f);
                    const float fres = 0.03f + 0.97f * cv * cv * cv * cv * cv;
                    float sky[3];
                    __nexa_g3_wx_skyat(2.0f * cosv * v[4] - vy, sky);
                    const float refl = (wet * 0.4f * fres + pool * (0.15f + 0.85f * fres)) * (1.0f - snow);
                    const float ndl = v[3] * L[0] + v[4] * L[1] + v[5] * L[2];
                    float spec = 0.0f;
                    if (ndl > 0.0f) {
                        const float rv = (2.0f * ndl * v[3] - L[0]) * vx + (2.0f * ndl * v[4] - L[1]) * vy + (2.0f * ndl * v[5] - L[2]) * vz;
                        if (rv > 0.0f) {
                            float q = rv * rv; q *= q; q *= q; q *= q; q *= q; q *= q;   // rv^64
                            spec = q * (wet + pool) * 1.6f;
                        }
                    }
                    add[0] += sky[0] * refl + spec * __nexa_g3_lr;
                    add[1] += sky[1] * refl + spec * __nexa_g3_lg;
                    add[2] += sky[2] * refl + spec * __nexa_g3_lb;
                }
                const float m255 = mul * 255.0f, a255 = fa * 255.0f;
                const float mv[6] = { v[0], v[1], v[2], m255, m255, m255 };
                const float av[6] = { v[0], v[1], v[2], add[0] * a255, add[1] * a255, add[2] * a255 };
                for (int q = 0; q < 6; q++) { tm[k * 6 + q] = mv[q]; ta[k * 6 + q] = av[q]; }
                const float c = (255.0f - m255) + av[3] + av[4] + av[5];
                change = c > change ? c : change;
            }
            if (change < 1.0f) continue;
            mulv.insert(mulv.end(), tm, tm + 18);
            addv.insert(addv.end(), ta, ta + 18);
        }
    }
    for (int pass = 0; pass < 2; pass++) {
        const std::vector<float>& src = pass == 0 ? mulv : addv;
        __nexa_g3_wx_blend(pass == 0 ? 2 : 1);
        __nexa_g3_batch_begin(1);
        for (size_t i = 0; i + 5 < src.size(); i += 6) {
            const float* v = src.data() + i;
            __nexa_g3_batch_vert(v[0], v[1], v[2], v[3], v[4], v[5]);
        }
        __nexa_g3_batch_end();
    }
    __nexa_g3_wx_blend(0);
}

@TR_FUNCS@// From gfx3d.present, over the finished scene: the surfaces as the weather
// has left them, the rain or snow -- stopping at whatever is over it, and
// rain splashing where it lands -- and a bolt.
static void __nexa_g3_wx_draw(void) {
    __nexa_G3Wx& x = __nexa_g3_wx;
    if (!x.set || @SHADOW@) return;
    const float rain = x.now[0], snow = x.now[1];
    const int saved_xf = __nexa_g3.xf_id;
    const int saved_fog = __nexa_g3_fog_on;
    __nexa_g3.xf_id = 1;      // the world, not the program's turn
    __nexa_g3_fog_on = 0;     // fog would add its colour; the layers fade below instead
    @HAVE_OFF@
    __nexa_g3_wx_world();
    float layer_reach = x.fog_end > 0.0f ? x.fog_end * 1.05f : 60.0f;
    if (layer_reach > 60.0f) layer_reach = 60.0f;
    __nexa_g3_wx_layer(layer_reach);
    @TR_WATER@

    const float ex = __nexa_g3.eye[0], ey = __nexa_g3.eye[1], ez = __nexa_g3.eye[2];
    const float H = 16.0f, S = 2.0f * H, below = 6.0f, SY = 22.0f;
    const float reach = x.fog_end > 0.0f && x.fog_end < 30.0f ? x.fog_end : 30.0f;
    // How bright a drop is: the light of the sky around it.
    const float lit = 0.35f * (x.sky[0] + x.sky[1] + x.sky[2]) / 3.0f + 0.65f * __nexa_g3_ambient;
    const float flash = 1.0f + 3.0f * x.flash;
    __nexa_g3_wx_blend(1);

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
            const float top = __nexa_g3_wx_top(px, pz);
            const float c0 = 255.0f * a * (0.10f + 0.22f * lit) * flash * (0.6f + 0.4f * __nexa_g3_wx_hash((unsigned)i, 5));
            if (py < top) {
                // Landed: for the first tenth of a second below the surface it
                // fell on, a splash -- a few drops thrown up and out.
                const float since = (top - py) / speed;
                if (since > 0.09f || top < ey - below) continue;
                @TR_SPLASH@
                const float k = 1.0f - since / 0.09f;
                const float c = c0 * 2.2f * k;
                const float sz = 0.04f + 0.08f * (1.0f - k);
                for (int s = 0; s < 4; s++) {
                    const float ang = 6.2831853f * (__nexa_g3_wx_hash((unsigned)i, 20 + s) + 0.25f * (float)s);
                    __nexa_g3_batch_vert(px, top + 0.01f, pz, c, c, c);
                    __nexa_g3_batch_vert(px + std::cos(ang) * sz, top + 0.01f + sz * (0.6f + 0.8f * k), pz + std::sin(ang) * sz, 0.0f, 0.0f, 0.0f);
                }
                continue;
            }
            // Seen for about a thirtieth of a second: that is the streak.
            float ex_t = 0.03f + 0.015f * __nexa_g3_wx_hash((unsigned)i, 4);
            __nexa_g3_batch_vert(px, py, pz, c0 * 0.92f, c0 * 0.96f, c0);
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
            if (py < __nexa_g3_wx_top(px, pz)) continue;   // settled, or under a roof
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
    @HAVE_ON@
}

static void __nexa_gfx3d_clear(int r, int g, int b) {
)NEXA_WX";
    auto fill = [&](const std::string& mark, const std::string& with) {
        for (size_t at = 0; (at = wx.find(mark, at)) != std::string::npos; ) { wx.replace(at, mark.size(), with); at += with.size(); }
    };
    fill("@SHADOW@", shadowOn);
    fill("@HAVE_OFF@", haveOff);
    fill("@HAVE_ON@", haveOn);
    fill("@SHDARK@", shadow ? "__nexa_g3_wx_shdark = d_;" : "(void)d_;");
    // A gfx3d.terrain is ground whose shape is known: water stands in its
    // hollows and runs down its channels, and snow gathers in its dips. Its
    // marks go, line and all, from a program without one.
    auto line = [&](const std::string& mark, const std::string& with) {
        const size_t at = wx.find(mark);
        if (at == std::string::npos) return;
        if (terrain) { wx.replace(at, mark.size(), with); return; }
        const size_t b = wx.rfind('\n', at) + 1;
        wx.erase(b, wx.find('\n', at) + 1 - b);
    };
    // A relief's stone takes the weather into its joints (see
    // gfx3d_weather_relief.inc); without one the map's line goes.
    if (s.find("static int __nexa_g3_relief_cur = 0;") != std::string::npos) gfx3dApplyWeatherRelief(s, wx);
    line("@RL_GRID@", "");
    line("@TR_FRAME@", "__nexa_g3_tr_frame();");
    line("@TR_SEEN@", "__nexa_g3_tr_seen(r.m);");
    line("@TR_CORNER@",
         "// On a terrain: how far below the ground around it (snow gathers\n"
         "    // there first), how much drains across it, and the water over it.\n"
         "    float tr_hol = 0.0f, tr_flo = 0.0f, tr_dep = 0.0f;\n"
         "    const int tr_on = __nexa_g3_tr_at(px, py, pz, x.wet, &tr_hol, &tr_flo, &tr_dep);");
    line("@TR_POOL@",
         "// A channel the hill drains down runs with water in a long rain;\n"
         "    // its puddles are the sheets in its hollows, not the noise's.\n"
         "    if (tr_on) {\n"
         "        float ch = (tr_flo - 0.25f) / 0.6f;\n"
         "        ch = ch < 0.0f ? 0.0f : (ch > 1.0f ? 1.0f : ch);\n"
         "        float rw = (wetness - 0.35f) / 0.5f;\n"
         "        rw = rw < 0.0f ? 0.0f : (rw > 1.0f ? 1.0f : rw);\n"
         "        const float run = ch * rw * (up > 0.6f ? 1.0f : 0.0f);\n"
         "        pool = tr_dep > 0.01f ? 0.0f : run;\n"
         "    }");
    line("@TR_SPLASH@", "if (__nexa_g3_tr_level(px, pz, x.wet) > -1e29f) continue;   // into water: a ring, not a splash");
    line("@TR_WATER@", "__nexa_g3_wx_water(layer_reach);");
    fill("@TR_SNOW@", terrain ? " - (tr_on ? 1.6f * tr_hol : 0.0f)" : "");
    // A terrain is one mesh of up to 128 by 128 cells.
    fill("@TR_MAXV@", terrain ? "100000" : "30000");
    // And the layer over it as far as the eye goes: more corners.
    fill("@TR_MAXL@", terrain ? "240000" : "60000");
    fill("@TR_WET@", terrain ? " * (tr_on ? 1.0f + 0.5f * tr_flo : 1.0f)" : "");
    {
        const size_t at = wx.find("@TR_FUNCS@");
        if (at != std::string::npos) wx.replace(at, 10, terrain ? std::string(R"NEXA_WT(// Standing water on a gfx3d.terrain: a sheet over each hollow at the level
// the rain has filled it to, laid over the ground as the layer is --
// multiplied in, the ground under it darker and browner the deeper it is,
// and added, the sky and the sun mirrored in it the more the more glancing
// the view, broken by the wind's ripples -- and, while it rains, rings
// spreading where drops land in it. The sheets are found again when the
// camera has gone a metre and a half or the water has risen or fallen.
static void __nexa_g3_wx_water(float reach) {
    __nexa_G3Wx& x = __nexa_g3_wx;
    const float show = 1.0f - x.cover;
    if (x.wet < 0.2f || show < 0.02f) return;
    const float ex = __nexa_g3.eye[0], ey = __nexa_g3.eye[1], ez = __nexa_g3.eye[2];
    static std::vector<float> sheet, mulv, addv;
    static float last_eye[3] = { 1e30f, 0.0f, 0.0f };
    static float last_wet = -1.0f, last_reach = -1.0f;
    static unsigned last_seen = 0;
    const unsigned seen = __nexa_g3_tr_seen_sig();
    const float mdx = ex - last_eye[0], mdz = ez - last_eye[2];
    int fresh = 0;
    if (mdx * mdx + mdz * mdz > 2.25f || std::fabs(x.wet - last_wet) > 0.01f || std::fabs(reach - last_reach) > 2.0f || seen != last_seen) {
        fresh = 1;
        last_eye[0] = ex; last_eye[1] = ey; last_eye[2] = ez;
        last_wet = x.wet; last_reach = reach; last_seen = seen;
        __nexa_g3_tr_sheets(ex, ez, reach + 2.0f, x.wet, sheet);
    }
    const size_t nv = sheet.size() / 4;
    float L[3] = { __nexa_g3_lx, __nexa_g3_ly, __nexa_g3_lz };
    const float ll = std::sqrt(L[0] * L[0] + L[1] * L[1] + L[2] * L[2]);
    if (ll > 1e-6f) { L[0] /= ll; L[1] /= ll; L[2] /= ll; }
    const float rain = x.now[0];
    const float flash = 1.0f + 2.0f * x.flash;
    // The ripples drift slowly: their light is worked out twenty times a
    // second, or when the eye or the sheets have moved.
    static float shade_t = -1e30f;
    static float shade_eye[3] = { 1e30f, 0.0f, 0.0f };
    static size_t shade_n = (size_t)-1;
    const float sdx = ex - shade_eye[0], sdy = ey - shade_eye[1], sdz = ez - shade_eye[2];
    const int reshade = fresh || nv != shade_n || x.t - shade_t > 0.05f || x.t < shade_t ||
                        sdx * sdx + sdy * sdy + sdz * sdz > 0.01f || x.flash > 0.01f;
    if (nv) {
        if (reshade) {
            shade_n = nv; shade_t = x.t;
            shade_eye[0] = ex; shade_eye[1] = ey; shade_eye[2] = ez;
            mulv.clear(); addv.clear();
            // The wind's ripples: the surface tilted a little this way and that,
            // the pattern drifting downwind; rougher in rain and in a storm.
            const float rough = 0.05f + 0.08f * rain + 0.1f * x.now[4];
            const float drift_x = x.wind_x * 0.35f * x.t, drift_z = x.wind_z * 0.35f * x.t;
            for (size_t i = 0; i < nv; i++) {
                const float* v = sheet.data() + i * 4;
                float vx = ex - v[0], vy = ey - v[1], vz = ez - v[2];
                const float d = std::sqrt(vx * vx + vy * vy + vz * vz);
                if (d > 1e-6f) { vx /= d; vy /= d; vz /= d; }
                float fa = 1.0f - d / reach;
                fa = fa < 0.0f ? 0.0f : (fa > 1.0f ? 1.0f : fa);
                fa = fa * fa * (3.0f - 2.0f * fa) * show;
                float dd = v[3] / 0.1f;
                dd = dd < 0.0f ? 0.0f : (dd > 1.0f ? 1.0f : dd);
                dd = dd * dd * (3.0f - 2.0f * dd);
                float deep = v[3] / 0.6f;
                deep = deep < 0.0f ? 0.0f : (deep > 1.0f ? 1.0f : deep);
                const float a = dd * fa;
                // Under the water: darker, and browner, the deeper.
                const float k = a * (0.38f + 0.4f * deep);
                const float mr = 1.0f - k * 0.92f, mg = 1.0f - k * 0.9f, mb = 1.0f - k;
                // The surface, ruffled.
                const float nx = rough * (__nexa_g3_wx_vnoise(v[0] * 0.9f + drift_x, v[2] * 0.9f + drift_z) - 0.5f);
                const float nz = rough * (__nexa_g3_wx_vnoise(v[2] * 0.9f + drift_z + 17.0f, v[0] * 0.9f + drift_x + 5.0f) - 0.5f);
                const float ny = std::sqrt(1.0f - nx * nx - nz * nz);
                const float cosv = nx * vx + ny * vy + nz * vz;
                const float cv = 1.0f - (cosv > 0.0f ? cosv : 0.0f);
                const float fres = 0.02f + 0.98f * cv * cv * cv * cv * cv;
                float sky[3];
                __nexa_g3_wx_skyat(2.0f * cosv * ny - vy, sky);
                const float refl = a * (0.1f + 0.9f * fres);
                const float ndl = nx * L[0] + ny * L[1] + nz * L[2];
                float spec = 0.0f;
                if (ndl > 0.0f) {
                    const float rv = (2.0f * ndl * nx - L[0]) * vx + (2.0f * ndl * ny - L[1]) * vy + (2.0f * ndl * nz - L[2]) * vz;
                    if (rv > 0.0f) {
                        float q = rv * rv; q *= q; q *= q; q *= q; q *= q; q *= q; q *= q;   // rv^128
                        spec = q * a * 4.0f;
                    }
                }
                const float mv[6] = { v[0], v[1], v[2], mr * 255.0f, mg * 255.0f, mb * 255.0f };
                const float av[6] = { v[0], v[1], v[2],
                                      (sky[0] * refl * flash + spec * __nexa_g3_lr) * 255.0f,
                                      (sky[1] * refl * flash + spec * __nexa_g3_lg) * 255.0f,
                                      (sky[2] * refl * flash + spec * __nexa_g3_lb) * 255.0f };
                mulv.insert(mulv.end(), mv, mv + 6);
                addv.insert(addv.end(), av, av + 6);
            }
        }
        for (int pass = 0; pass < 2; pass++) {
            const std::vector<float>& src = pass == 0 ? mulv : addv;
            __nexa_g3_wx_blend(pass == 0 ? 2 : 1);
            __nexa_g3_batch_begin(1);
            for (size_t i = 0; i + 5 < src.size(); i += 6) {
                const float* q = src.data() + i;
                __nexa_g3_batch_vert(q[0], q[1], q[2], q[3], q[4], q[5]);
            }
            __nexa_g3_batch_end();
        }
    }
    // Rings where the drops land: each of several hundred places near the
    // camera takes a drop about twice a second, somewhere new each time, and
    // its ring spreads to a hand's width and fades.
    if (rain >= 0.03f) {
        const float lit = 0.35f * (x.sky[0] + x.sky[1] + x.sky[2]) / 3.0f + 0.65f * __nexa_g3_ambient;
        const int n = (int)(900.0f * rain * show);
        __nexa_g3_wx_blend(1);
        __nexa_g3_batch_begin_lines();
        for (int i = 0; i < n; i++) {
            const float rate = 1.6f + 0.8f * __nexa_g3_wx_hash((unsigned)i, 7);
            const float ph = x.t * rate + __nexa_g3_wx_hash((unsigned)i, 8);
            const float cyc = std::floor(ph), age = ph - cyc;
            const unsigned seed = (unsigned)i * 7919u + (unsigned)(int)cyc * 104729u;
            const float rr = 12.0f * std::sqrt(__nexa_g3_wx_hash(seed, 0));
            const float an = 6.2831853f * __nexa_g3_wx_hash(seed, 1);
            const float px = ex + rr * std::cos(an), pz = ez + rr * std::sin(an);
            const float lv = __nexa_g3_tr_level(px, pz, x.wet);
            if (lv < -1e29f) continue;
            const float dx = px - ex, dy = lv - ey, dz = pz - ez;
            const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
            const float a = 1.0f - d / 12.0f;
            if (a <= 0.0f) continue;
            const float c = 255.0f * a * (1.0f - age) * (1.0f - age) * (0.25f + 0.5f * lit) * show;
            const float r0 = 0.02f + 0.16f * age;
            float ox = r0, oz = 0.0f;
            for (int sgm = 1; sgm <= 10; sgm++) {
                const float t = 0.6283185f * (float)sgm;
                const float qx = r0 * std::cos(t), qz = r0 * std::sin(t);
                __nexa_g3_batch_vert(px + ox, lv + 0.004f, pz + oz, c, c, c);
                __nexa_g3_batch_vert(px + qx, lv + 0.004f, pz + qz, c, c, c);
                ox = qx; oz = qz;
            }
        }
        __nexa_g3_batch_end();
    }
    __nexa_g3_wx_blend(0);
}

)NEXA_WT") : std::string());
    }
    if (terrain) {
        // The terrain's own block comes after the runtime; what weather asks
        // of it is declared here.
        wx = "static unsigned __nexa_g3_tr_seen_sig(void);\n"
             "static void __nexa_g3_tr_frame(void);\n"
             "static void __nexa_g3_tr_seen(const __nexa_G3Mesh* m);\n"
             "static int __nexa_g3_tr_at(float px, float py, float pz, float w, float* hol, float* flo, float* dep);\n"
             "static float __nexa_g3_tr_level(float px, float pz, float w);\n"
             "static void __nexa_g3_tr_sheets(float ex, float ez, float reach, float w, std::vector<float>& out);\n" + wx;
    }
    put("static void __nexa_gfx3d_clear(int r, int g, int b) {\n", wx);

    put("    if (b < 0) b = 0; if (b > 255) b = 255;\n"
        "    // Vulkan is Windows's alone,",
        "    if (b < 0) b = 0; if (b > 255) b = 255;\n"
        "    __nexa_g3_wx_frame(&r, &g, &b);\n"
        "    // Vulkan is Windows's alone,");

    // The sky goes up as soon as a frame is cleared, under everything drawn.
    put("        __nexa_g3_overlay_frame(__nexa_g3.w, __nexa_g3.h);\n        return;\n",
        "        __nexa_g3_overlay_frame(__nexa_g3.w, __nexa_g3.h);\n        __nexa_g3_wx_sky();\n        return;\n");
    put("    __nexa_g3_overlay_frame(__nexa_g3.w, __nexa_g3.h);\n}\n",
        "    __nexa_g3_overlay_frame(__nexa_g3.w, __nexa_g3.h);\n    __nexa_g3_wx_sky();\n}\n");

    put("static void __nexa_gfx3d_present(void) {\n"
        "    if (!__nexa_g3.ready) return;\n",
        "static void __nexa_gfx3d_present(void) {\n"
        "    if (!__nexa_g3.ready) return;\n"
        "    __nexa_g3_wx_draw();\n");
}
