// Semantics cover for gfx3d.gltf: loading, skinning and animation, executed.
//
// Where a skinned corner lands is arithmetic, like the transform's, and the
// easy mistakes in it -- a matrix multiplied in the wrong order, an inverse
// bind matrix left out, a quaternion read w-first -- all still produce a
// model that moves, just not the way the file says. So a small file is
// written here, byte by byte, and the corners are checked where they should be.
//
// The file: two joints, A at the origin and B one unit above it as A's child,
// and one triangle: two corners on A, one on B. Two animations: "Turn" turns B
// 90 degrees about Z over a second (LINEAR), and "Lift" moves A up 3 units at
// one second (STEP). B's inverse bind matrix moves it back down by one, so in
// the rest pose every corner is where the file put it.
//
// No window is opened; none of this touches one. Built and run by
// Tests/gfx3d_cases.sh. NEXA_GEN is the generated .cpp of a program that
// calls the glTF functions.

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#ifndef NEXA_GEN
#error "define NEXA_GEN to the generated C++ file"
#endif

#define main __nexa_program_main
#include NEXA_GEN
#undef main

static int failures = 0;

static void expect_corner(const char* what, int id, int corner, float x, float y, float z) {
    const std::vector<float>& p = __nexa_g3_models[(size_t)id].p;
    if (p.size() < (size_t)corner * 3 + 3) {
        std::printf("FAIL %s: the model has no corner %d\n", what, corner);
        failures++;
        return;
    }
    const float gx = p[(size_t)corner * 3], gy = p[(size_t)corner * 3 + 1], gz = p[(size_t)corner * 3 + 2];
    if (std::fabs(gx - x) > 1e-4f || std::fabs(gy - y) > 1e-4f || std::fabs(gz - z) > 1e-4f) {
        std::printf("FAIL %s: corner %d want %.4f %.4f %.4f, got %.4f %.4f %.4f\n", what, corner, x, y, z, gx, gy, gz);
        failures++;
    }
}

static void expect_eq(const char* what, double got, double want) {
    if (std::fabs(got - want) > 1e-6) {
        std::printf("FAIL %s: want %g, got %g\n", what, want, got);
        failures++;
    }
}

static void put_f(std::string& b, float f) { char c[4]; std::memcpy(c, &f, 4); b.append(c, 4); }
static void put_u16(std::string& b, unsigned v) { b += (char)(v & 0xFF); b += (char)((v >> 8) & 0xFF); }
static void put_u32(std::string& b, unsigned v) { for (int i = 0; i < 4; i++) b += (char)((v >> (8 * i)) & 0xFF); }

// The binary buffer, and the JSON that describes it. Offsets are worked out
// as the pieces are appended, so the views below cannot drift from the data.
struct Built { std::string bin; std::string json; };

static Built build(const std::string& buffer_uri) {
    std::string b;
    const size_t o_pos = b.size();
    const float pos[9] = {0, 0, 0,  1, 0, 0,  0, 2, 0};
    for (float f : pos) put_f(b, f);
    const size_t o_joints = b.size();  // unsigned bytes, 4 a corner
    const unsigned char joints[12] = {0, 0, 0, 0,  0, 0, 0, 0,  1, 0, 0, 0};
    b.append((const char*)joints, 12);
    const size_t o_weights = b.size();
    const float weights[12] = {1, 0, 0, 0,  1, 0, 0, 0,  1, 0, 0, 0};
    for (float f : weights) put_f(b, f);
    const size_t o_ind = b.size();
    put_u16(b, 0); put_u16(b, 1); put_u16(b, 2); put_u16(b, 0);  // padded to 4
    const size_t o_ibm = b.size();
    const float ibm[32] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1,
                           1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, -1, 0, 1};
    for (float f : ibm) put_f(b, f);
    const size_t o_time = b.size();
    put_f(b, 0.0f); put_f(b, 1.0f);
    const size_t o_rot = b.size();
    const float s = std::sqrt(0.5f);
    const float rot[8] = {0, 0, 0, 1,  0, 0, s, s};  // x, y, z, w: 90 degrees about Z
    for (float f : rot) put_f(b, f);
    const size_t o_lift = b.size();
    const float lift[6] = {0, 0, 0,  0, 3, 0};
    for (float f : lift) put_f(b, f);
    while (b.size() % 4) b += '\0';

    auto view = [](size_t off, size_t len) {
        return "{\"buffer\":0,\"byteOffset\":" + std::to_string(off) + ",\"byteLength\":" + std::to_string(len) + "}";
    };
    std::string j = "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0,2]}],";
    j += "\"nodes\":[{\"name\":\"A\",\"children\":[1]},{\"name\":\"B\",\"translation\":[0,1,0]},{\"mesh\":0,\"skin\":0}],";
    j += "\"skins\":[{\"joints\":[0,1],\"inverseBindMatrices\":4}],";
    j += "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"JOINTS_0\":1,\"WEIGHTS_0\":2},\"indices\":3}]}],";
    j += "\"animations\":[";
    j += "{\"name\":\"Turn\",\"samplers\":[{\"input\":5,\"output\":6}],\"channels\":[{\"sampler\":0,\"target\":{\"node\":1,\"path\":\"rotation\"}}]},";
    j += "{\"name\":\"Lift\",\"samplers\":[{\"input\":5,\"output\":7,\"interpolation\":\"STEP\"}],\"channels\":[{\"sampler\":0,\"target\":{\"node\":0,\"path\":\"translation\"}}]}],";
    j += "\"accessors\":[";
    j += "{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},";
    j += "{\"bufferView\":1,\"componentType\":5121,\"count\":3,\"type\":\"VEC4\"},";
    j += "{\"bufferView\":2,\"componentType\":5126,\"count\":3,\"type\":\"VEC4\"},";
    j += "{\"bufferView\":3,\"componentType\":5123,\"count\":3,\"type\":\"SCALAR\"},";
    j += "{\"bufferView\":4,\"componentType\":5126,\"count\":2,\"type\":\"MAT4\"},";
    j += "{\"bufferView\":5,\"componentType\":5126,\"count\":2,\"type\":\"SCALAR\"},";
    j += "{\"bufferView\":6,\"componentType\":5126,\"count\":2,\"type\":\"VEC4\"},";
    j += "{\"bufferView\":7,\"componentType\":5126,\"count\":2,\"type\":\"VEC3\"}],";
    j += "\"bufferViews\":[" + view(o_pos, 36) + "," + view(o_joints, 12) + "," + view(o_weights, 48) + "," +
         view(o_ind, 6) + "," + view(o_ibm, 128) + "," + view(o_time, 8) + "," + view(o_rot, 32) + "," +
         view(o_lift, 24) + "],";
    j += "\"buffers\":[{\"byteLength\":" + std::to_string(b.size()) + buffer_uri + "}]}";
    while (j.size() % 4) j += ' ';
    return {b, j};
}

static void write(const char* path, const std::string& data) {
    std::FILE* f = std::fopen(path, "wb");
    std::fwrite(data.data(), 1, data.size(), f);
    std::fclose(f);
}

static std::string glb(const Built& x) {
    std::string out = "glTF";
    put_u32(out, 2);
    put_u32(out, (unsigned)(12 + 8 + x.json.size() + 8 + x.bin.size()));
    put_u32(out, (unsigned)x.json.size());
    put_u32(out, 0x4E4F534Au);
    out += x.json;
    put_u32(out, (unsigned)x.bin.size());
    put_u32(out, 0x004E4942u);
    out += x.bin;
    return out;
}

static std::string base64(const std::string& in) {
    static const char* t = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    size_t i = 0;
    for (; i + 2 < in.size(); i += 3) {
        const unsigned v = ((unsigned char)in[i] << 16) | ((unsigned char)in[i + 1] << 8) | (unsigned char)in[i + 2];
        out += t[(v >> 18) & 63]; out += t[(v >> 12) & 63]; out += t[(v >> 6) & 63]; out += t[v & 63];
    }
    if (i + 1 == in.size()) {
        const unsigned v = (unsigned char)in[i] << 16;
        out += t[(v >> 18) & 63]; out += t[(v >> 12) & 63]; out += "==";
    } else if (i + 2 == in.size()) {
        const unsigned v = ((unsigned char)in[i] << 16) | ((unsigned char)in[i + 1] << 8);
        out += t[(v >> 18) & 63]; out += t[(v >> 12) & 63]; out += t[(v >> 6) & 63]; out += '=';
    }
    return out;
}

int main() {
    const Built x = build("");
    write("gltf_sem.glb", glb(x));
    const int id = __nexa_gfx3d_gltf("gltf_sem.glb");
    if (id < 1) {
        std::printf("FAIL load: gfx3d.gltf answered %d for a valid .glb\n", id);
        return 1;
    }
    expect_eq("model_tris", __nexa_gfx3d_model_tris(id), 1);
    expect_eq("clips", __nexa_gfx3d_clips(id), 2);
    expect_eq("clip Turn", __nexa_gfx3d_clip(id, "Turn"), 0);
    expect_eq("clip Lift", __nexa_gfx3d_clip(id, "Lift"), 1);
    expect_eq("clip missing", __nexa_gfx3d_clip(id, "Walk"), -1);
    expect_eq("clip_length", __nexa_gfx3d_clip_length(id, 0), 1.0);
    expect_eq("model_texture without one", __nexa_gfx3d_model_texture(id), 0);
    expect_eq("same path, same handle", __nexa_gfx3d_gltf("gltf_sem.glb"), id);

    // The rest pose is the file's own positions.
    expect_corner("rest", id, 0, 0, 0, 0);
    expect_corner("rest", id, 1, 1, 0, 0);
    expect_corner("rest", id, 2, 0, 2, 0);
    // The size gfx3d.draw divides by is the rest pose's: 2 units tall.
    expect_eq("rest size", __nexa_g3_models[(size_t)id].inv, 0.5);

    // B turned 90 degrees about Z carries the corner on it from (0, 2) to (-1, 1).
    expect_eq("pose answers", __nexa_gfx3d_pose(id, 0, 1.0), 1);
    expect_corner("Turn at 1", id, 0, 0, 0, 0);
    expect_corner("Turn at 1", id, 2, -1, 1, 0);
    // Halfway is 45 degrees: a quaternion interpolated, not its numbers lerped
    // (which here happens to agree; see the clamped and blended cases below).
    const float h = std::sqrt(0.5f);
    __nexa_gfx3d_pose(id, 0, 0.5);
    expect_corner("Turn at 0.5", id, 2, -h, 1 + h, 0);
    // Past the end holds the last key, before the start the first.
    __nexa_gfx3d_pose(id, 0, 7.0);
    expect_corner("Turn past the end", id, 2, -1, 1, 0);
    __nexa_gfx3d_pose(id, 0, -3.0);
    expect_corner("Turn before the start", id, 2, 0, 2, 0);
    // A blend halfway between the end of Turn and the rest pose is the middle.
    __nexa_gfx3d_pose(id, 0, 1.0, -1, 0.0, 0.5);
    expect_corner("Turn blended with rest", id, 2, -h, 1 + h, 0);
    // STEP holds a key until the next one: at 0.5 A has not moved yet.
    __nexa_gfx3d_pose(id, 1, 0.5);
    expect_corner("Lift STEP at 0.5", id, 1, 1, 0, 0);
    __nexa_gfx3d_pose(id, 1, 1.0);
    expect_corner("Lift STEP at 1", id, 1, 1, 3, 0);
    expect_corner("Lift carries the child joint", id, 2, 0, 5, 0);
    // Clip -1 is the rest pose again.
    __nexa_gfx3d_pose(id, -1, 0.0);
    expect_corner("back to rest", id, 2, 0, 2, 0);
    // A clip that does not exist is refused and changes nothing.
    expect_eq("pose of a missing clip", __nexa_gfx3d_pose(id, 5, 0.0), 0);
    expect_eq("pose of a missing model", __nexa_gfx3d_pose(99, 0, 0.0), 0);

    // The pose reaches the mesh gfx3d.draw sends: normalised, and marked to go again.
    __nexa_gfx3d_pose(id, 0, 1.0);
    const __nexa_G3Model& mm = __nexa_g3_models[(size_t)id];
    if (mm.mesh.pos.size() != 9 || !mm.mesh.pos_dirty) {
        std::printf("FAIL pose: the mesh was not rebuilt and marked to be sent again\n");
        failures++;
    } else {
        // (-1, 1, 0) less the rest box's centre (0.5, 1, 0), halved.
        expect_eq("mesh x", mm.mesh.pos[6], (-1.0 - 0.5) * 0.5);
        expect_eq("mesh y", mm.mesh.pos[7], 0.0);
    }

    // The same file as .gltf text, its buffer in a base64 data: URI.
    const Built y = build(",\"uri\":\"data:application/octet-stream;base64," + base64(x.bin) + "\"");
    write("gltf_sem.gltf", y.json);
    const int id2 = __nexa_gfx3d_gltf("gltf_sem.gltf");
    if (id2 < 1) {
        std::printf("FAIL load: gfx3d.gltf refused the .gltf with a data: URI\n");
        failures++;
    } else {
        __nexa_gfx3d_pose(id2, 0, 1.0);
        expect_corner(".gltf Turn at 1", id2, 2, -1, 1, 0);
    }

    // Broken files are refused, not drawn wrong.
    std::string cut = glb(x);
    cut.resize(cut.size() - 40);
    write("gltf_cut.glb", cut);
    expect_eq("truncated .glb", __nexa_gfx3d_gltf("gltf_cut.glb"), 0);
    Built sp = x;
    const std::string first = "{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}";
    sp.json.replace(sp.json.find(first), first.size(),
        "{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\",\"sparse\":{\"count\":0}}");
    while (sp.json.size() % 4) sp.json += ' ';
    write("gltf_sparse.glb", glb(sp));
    expect_eq("sparse accessor", __nexa_gfx3d_gltf("gltf_sparse.glb"), 0);
    write("gltf_junk.glb", "glTF this is not a model at all");
    expect_eq("junk", __nexa_gfx3d_gltf("gltf_junk.glb"), 0);
    expect_eq("missing file", __nexa_gfx3d_gltf("gltf_no_such_file.glb"), 0);

    if (failures) {
        std::printf("%d failure(s)\n", failures);
        return 1;
    }
    std::printf("gltf semantics ok\n");
    return 0;
}
