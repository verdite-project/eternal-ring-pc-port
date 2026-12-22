// The renderer drawn with made-up scenes, headless, its pictures read back and checked by number. Each group is a test
// of its own: er_render_test GROUP [--dump DIR]. Vulkan's validation is on wherever it is installed, and any message
// of it is a failure. Exit 77: no Vulkan 1.3 here, which is
// a failure when ER_RENDER_NEEDS_GPU is set (CI, where a software Vulkan is installed).
#include "frame_clock.h"
#include "layers.h"
#include "render.h"
#include "screen.h"
#include "ui.h"
#include "scene.h"
#include "texmem.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <thread>
#include <vector>

#ifdef RENDER_SDL
#include <SDL3/SDL.h>
#endif

namespace {

int failures, checks;
std::string dump_to;

#define CHECK(ok, ...)                                                                                                 \
    do {                                                                                                               \
        checks++;                                                                                                      \
        if (!(ok)) {                                                                                                   \
            failures++;                                                                                                \
            printf("%s:%d: ", __FILE__, __LINE__);                                                                     \
            printf(__VA_ARGS__);                                                                                       \
            printf("\n");                                                                                              \
        }                                                                                                              \
    } while (0)

struct Picture {
    int w, h;
    std::vector<uint32_t> p;
    uint32_t at(int x, int y) const { return p[size_t(y) * w + x]; }
    int r(int x, int y) const { return at(x, y) & 255; }
    int g(int x, int y) const { return (at(x, y) >> 8) & 255; }
    int b(int x, int y) const { return (at(x, y) >> 16) & 255; }
};

Picture read(const char *name, float t = 1) {
    Picture out;
    render_picture_size(&out.w, &out.h);
    out.p.resize(size_t(out.w) * out.h);
    CHECK(render_read_picture(t, out.p.data(), out.w, out.h), "%s: no picture", name);
    if (!dump_to.empty()) {
        std::string path = dump_to + "/" + name + ".ppm";
        if (FILE *f = fopen(path.c_str(), "wb")) {
            fprintf(f, "P6\n%d %d\n255\n", out.w, out.h);
            for (uint32_t c : out.p)
                fwrite(&c, 1, 3, f);
            fclose(f);
        }
    }
    return out;
}

bool near(int a, double b, double by = 1.01) { return std::fabs(a - b) <= by; }

#define CHECK_RGB(pic, x, y, R, G, B, by)                                                                              \
    CHECK(near((pic).r(x, y), R, by) && near((pic).g(x, y), G, by) && near((pic).b(x, y), B, by),                      \
          "at %d,%d: %d %d %d, not %.1f %.1f %.1f", x, y, (pic).r(x, y), (pic).g(x, y), (pic).b(x, y), double(R),      \
          double(G), double(B))

const float IDENTITY[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
const float Z_SCALE = 16777471.0f;

RenderCamera game_camera() {
    RenderCamera c{};
    memcpy(c.view, IDENTITY, sizeof c.view);
    c.focal[0] = 512;
    c.focal[1] = 256;
    c.centre[0] = 320;
    c.centre[1] = 112;
    c.z_scale = Z_SCALE;
    c.z_offset = -256;
    return c;
}

void begin(uint8_t r = 0, uint8_t g = 0, uint8_t b = 0, bool half_line = false) {
    RenderFrameInfo info{};
    info.half_line = half_line;
    info.clear[0] = r;
    info.clear[1] = g;
    info.clear[2] = b;
    render_frame_begin(&info);
}

void settings(bool strict, std::function<void(RenderSettings &)> more = {}) {
    RenderSettings s{};
    s.strict = strict;
    if (more)
        more(s);
    render_set_settings(&s);
}

// A rectangle facing the camera at distance w that covers the screen from x0,y0 to x1,y1 (640x224).
RenderMesh screen_quad(float x0, float y0, float x1, float y1, float w, const float colour[4], RenderTexture tex = 0,
                       float slope = 0) {
    RenderVertex v[4]{};
    for (int i = 0; i < 4; i++) {
        float x = i & 1 ? x1 : x0, y = i & 2 ? y1 : y0, d = i & 1 ? w + slope : w;
        v[i].position[0] = (x - 320) * d / 512;
        v[i].position[1] = (y - 112) * d / 256;
        v[i].position[2] = d;
        v[i].normal[2] = -1;
        v[i].uv[0] = float(i & 1);
        v[i].uv[1] = float(i >> 1);
        v[i].uv[2] = 1;
        memcpy(v[i].colour, colour, sizeof v[i].colour);
    }
    const uint32_t index[6] = {0, 1, 2, 2, 1, 3};
    RenderMeshPart part{0, 6, tex, true};
    return render_mesh_create(v, 4, index, 6, &part, 1);
}

RenderInstance instance_of(RenderMesh mesh, RenderCameraId camera) {
    RenderInstance in{};
    in.mesh = mesh;
    in.camera = camera;
    in.bones = &IDENTITY;
    in.bone_count = 1;
    in.shade = RENDER_SHADE_VERTEX;
    in.state.depth_write = true;
    for (float &t : in.tint)
        t = 1;
    in.fog[0] = 255;
    in.tag = "test";
    return in;
}

const float RED[4] = {200, 0, 0, 128}, GREEN[4] = {0, 200, 0, 128}, BLUE[4] = {0, 0, 200, 128},
            GREY[4] = {100, 60, 20, 128};

uint32_t rgba(uint32_t r, uint32_t g, uint32_t b, uint32_t a) { return r | g << 8 | b << 16 | a << 24; }

RenderStyle2d style_of(RenderBlend blend, RenderTexture tex = 0) {
    RenderStyle2d s{};
    s.blend = blend;
    s.texture = tex;
    s.nearest = true;
    s.tag = "test 2d";
    return s;
}

void sprite(const RenderStyle2d &s, float x0, float y0, float x1, float y1, uint8_t r, uint8_t g, uint8_t b,
            uint8_t a) {
    RenderPoint2d p[2] = {{x0, y0, 0, 0, 1, {r, g, b, a}}, {x1, y1, 1, 1, 1, {r, g, b, a}}};
    render_sprite(&s, p);
}

// ---- memory: the texture memory's layout and what makes a texture the same one ----

void test_memory() {
    using TM = render::TextureMemory;
    TM m;
    std::vector<uint32_t> words(64 * 32);
    for (uint32_t i = 0; i < words.size(); i++)
        words[i] = i * 0x01010101u ^ i << 13;
    m.upload(0x100, 1, TM::CT32, 0, 0, 64, 32, words.data());
    auto tex0 = [](uint64_t block, uint64_t width, uint64_t format, uint64_t w, uint64_t h, uint64_t clut) {
        return block | width << 14 | format << 20 | w << 26 | h << 30 | 1ull << 34 | clut << 37;
    };
    CHECK(m.decode(TM::Tex0(tex0(0x100, 1, TM::CT32, 6, 5, 0))) == words, "32-bit texels do not come back");

    // The GS User's Manual's byte order in a block's first column, read through a 32-bit upload of bytes in order.
    TM b;
    uint8_t ramp[256];
    for (int i = 0; i < 256; i++)
        ramp[i] = uint8_t(i);
    uint32_t block[64];
    const int word_x[16] = {0, 1, 0, 1, 2, 3, 2, 3, 4, 5, 4, 5, 6, 7, 6, 7};
    const int word_y[16] = {0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1};
    for (int c = 0; c < 4; c++)
        for (int i = 0; i < 16; i++)
            memcpy(&block[(c * 2 + word_y[i]) * 8 + word_x[i]], ramp + c * 64 + i * 4, 4);
    b.upload(0, 1, TM::CT32, 0, 0, 8, 8, block);
    uint32_t palette[256];
    for (uint32_t i = 0; i < 256; i++) { // CSM1: the second and third eight of each 32 change places
        uint32_t at = (i & 0xE7) | (i & 8) << 1 | (i & 16) >> 1;
        palette[at] = i | 0x80000000u;
    }
    b.upload(0x40, 1, TM::CT32, 0, 0, 16, 16, palette);
    auto t8 = b.decode(TM::Tex0(tex0(0, 2, TM::T8, 4, 4, 0x40)));
    const uint8_t row0[16] = {0, 4, 16, 20, 32, 36, 48, 52, 2, 6, 18, 22, 34, 38, 50, 54};
    const uint8_t row1[16] = {8, 12, 24, 28, 40, 44, 56, 60, 10, 14, 26, 30, 42, 46, 58, 62};
    const uint8_t row2[16] = {33, 37, 49, 53, 1, 5, 17, 21, 35, 39, 51, 55, 3, 7, 19, 23};
    for (int x = 0; x < 16; x++)
        CHECK((t8[x] & 255) == row0[x] && (t8[16 + x] & 255) == row1[x] && (t8[32 + x] & 255) == row2[x],
              "8-bit texel %d: %u %u %u", x, t8[x] & 255, t8[16 + x] & 255, t8[32 + x] & 255);

    // Every format comes back as it went in.
    for (int f : {TM::T8, TM::T4, TM::CT16, TM::CT16S}) {
        TM r;
        int bits = f == TM::T8 ? 8 : f == TM::T4 ? 4 : 16;
        std::vector<uint8_t> in(size_t(128 * 64 * bits / 8));
        srand(5);
        for (auto &c : in)
            c = uint8_t(rand());
        r.upload(0x200, 2, f, 0, 0, 128, 64, in.data());
        if (bits != 16) {
            for (uint32_t i = 0; i < 256; i++)
                palette[(i & 0xE7) | (i & 8) << 1 | (i & 16) >> 1] = i;
            r.upload(0x3000, 1, TM::CT32, 0, 0, 16, 16, palette);
        }
        auto out = r.decode(TM::Tex0(tex0(0x200, 2, uint64_t(f), 7, 6, 0x3000)));
        bool same = true;
        for (int i = 0; i < 128 * 64; i++) {
            uint32_t want = f == TM::T8 ? in[i] : f == TM::T4 ? (in[i / 2] >> (i % 2 * 4)) & 15 : 0;
            if (bits == 16) {
                uint32_t v = in[i * 2] | in[i * 2 + 1] << 8;
                want = (v & 31) << 3 | (v >> 5 & 31) << 11 | (v >> 10 & 31) << 19 | (v >> 15) << 31;
            }
            same &= out[i] == want;
        }
        CHECK(same, "format %d does not come back", f);
    }

    // Identity: the content, not the place.
    auto id = [&](TM &tm, uint64_t bits) { return tm.identity(TM::Tex0(bits)); };
    TM i;
    i.upload(0, 1, TM::CT32, 0, 0, 64, 32, words.data());
    i.upload(0x400, 1, TM::CT32, 0, 0, 64, 32, words.data());
    auto a = id(i, tex0(0, 1, TM::CT32, 6, 5, 0));
    CHECK(a == id(i, tex0(0x400, 1, TM::CT32, 6, 5, 0)), "the same picture elsewhere is another texture");
    CHECK(!(a == id(i, tex0(0, 1, TM::CT32, 5, 5, 0))), "another shape is the same texture");
    i.copy(0, 1, 0, 1, 0, 1, 0, 0, TM::CT32, 64, 31); // scrolled up a line
    CHECK(!(a == id(i, tex0(0, 1, TM::CT32, 6, 5, 0))), "a scrolled picture is the same texture");
    auto up = i.decode(TM::Tex0(tex0(0, 1, TM::CT32, 6, 5, 0)));
    CHECK(up[0] == words[64] && up[30 * 64 + 5] == words[31 * 64 + 5], "a copy within a texture went wrong");
    i.upload(0, 1, TM::CT32, 0, 0, 64, 32, words.data());
    CHECK(a == id(i, tex0(0, 1, TM::CT32, 6, 5, 0)), "the picture put back is another texture");
}

// ---- between: pictures between two frames, by number ----

render::Frame frame_with(std::vector<std::pair<uint64_t, float>> things, float camera_x = 0, float camera_turn = 0) {
    render::Frame f;
    RenderCamera c = game_camera();
    float s = std::sin(camera_turn), k = std::cos(camera_turn);
    // (turned about y, and mirrored in y as the game's is)
    float v[4][4] = {{k, 0, -s, 0}, {0, -1, 0, 0}, {s, 0, k, 0}, {-camera_x * k, 0, camera_x * s, 1}};
    memcpy(c.view, v, sizeof v);
    f.cameras.push_back({c, 1});
    for (auto &t : things) {
        render::SceneInstance i{};
        i.in.id = {t.first, 0, 0};
        i.in.bone_count = 1;
        i.first_bone = uint32_t(f.bones.size());
        render::Matrix m;
        memcpy(m.m, IDENTITY, sizeof m.m);
        m.m[3][0] = t.second;
        f.bones.push_back(m);
        f.instances.push_back(i);
    }
    return f;
}

// A wall through the place 0,0,1000, turned away from the eye: 2 * half wide and high, in cells of its own size, `by`
// nearer than the plane, each corner a little off it by `noise`.
RenderMesh wall(float half, int cells, const float colour[4], float by = 0, float noise = 0) {
    std::vector<RenderVertex> v;
    std::vector<uint32_t> index;
    const float turn = 1.2f;
    for (int y = 0; y <= cells; y++)
        for (int x = 0; x <= cells; x++) {
            RenderVertex c{};
            float along = (float(x) / float(cells) * 2 - 1) * half, up = (float(y) / float(cells) * 2 - 1) * half;
            float off = by + noise * float((x * 7 + y * 3) % 5 - 2) / 2;
            c.position[0] = along * std::cos(turn) + off * std::sin(turn);
            c.position[1] = up;
            c.position[2] = 1000 + along * std::sin(turn) - off * std::cos(turn);
            memcpy(c.colour, colour, sizeof c.colour);
            v.push_back(c);
            if (x < cells && y < cells) {
                uint32_t at = uint32_t(y * (cells + 1) + x), below = at + uint32_t(cells) + 1;
                index.insert(index.end(), {at, at + 1, below, below, at + 1, below + 1});
            }
        }
    RenderMeshPart part{0, uint32_t(index.size()), 0, true, false};
    return render_mesh_create(v.data(), uint32_t(v.size()), index.data(), uint32_t(index.size()), &part, 1);
}

// Models in one plane: the first drawn is seen, wherever the camera stands; and nothing else changes.
void test_layers() {
    // Within a mesh: a square, the same with its other diagonal, one beside it, one a decal's height over it.
    std::vector<RenderVertex> v;
    std::vector<uint32_t> index;
    auto square = [&](float x, float y, float z, uint16_t bone, bool other) {
        uint32_t at = uint32_t(v.size());
        for (int i = 0; i < 4; i++) {
            RenderVertex c{};
            c.position[0] = x + float(i & 1) * 10;
            c.position[1] = y + float(i >> 1) * 10;
            c.position[2] = z;
            c.bone = bone;
            v.push_back(c);
        }
        for (uint32_t i : other ? std::vector<uint32_t>{0, 1, 3, 0, 3, 2} : std::vector<uint32_t>{0, 1, 2, 2, 1, 3})
            index.push_back(at + i);
    };
    square(0, 0, 5, 0, false);
    square(0, 0, 5.01f, 0, true);
    square(10, 0, 5, 0, false);
    square(0, 0, 5.1f, 0, false);
    square(0, 0, 5, 1, false);
    square(5, 5, 5, 0, false);
    auto solid = render::make_solid(v.data(), uint32_t(v.size()), index.data(), uint32_t(index.size()));
    std::vector<uint8_t> got = render::layers_within(*solid), want = {0, 0, 1, 1, 0, 0, 0, 0, 0, 0};
    for (size_t i = 0; i < want.size(); i++)
        CHECK(got[i] == want[i], "triangle %d in layer %d, not %d", int(i), got[i], want[i]);
    CHECK(got[10] == 2 || got[11] == 2, "no third layer: %d %d", got[10], got[11]);

    // On the screen, with the camera going by in small steps. `first` and `second` are drawn in this order.
    auto film = [](RenderMesh first, RenderMesh second, const char *name, int frames, auto &&wrong) {
        int bad = 0;
        for (int k = 0; k < frames; k++) {
            RenderCamera cam = game_camera();
            cam.view[3][0] = float(k) * 0.37f;
            cam.view[3][1] = float(k) * 0.21f;
            cam.view[3][2] = float(k) * -0.53f;
            begin();
            RenderCameraId c = render_add_camera(&cam, 1);
            for (RenderMesh m : {first, second}) {
                RenderInstance in = instance_of(m, c);
                render_draw(&in);
            }
            render_frame_end();
            Picture p = read(name);
            if (k < 2) // (what has just come is not looked at yet)
                continue;
            for (int y = p.h / 2 - 40; y < p.h / 2 + 40; y++)
                for (int x = p.w / 2 - 15; x < p.w / 2 + 15; x++)
                    bad += wrong(p, x, y);
        }
        return bad;
    };
    auto red = [](const Picture &p, int x, int y) { return p.r(x, y) > 100; };
    auto green = [](const Picture &p, int x, int y) { return p.g(x, y) > 100; };
    settings(false, [](RenderSettings &s) { s.width = 1280, s.height = 960; });
    RenderMesh one = wall(400, 1, RED), other = wall(300, 7, GREEN, 0, 0.01f), over = wall(300, 7, GREEN, 0.3f),
               behind = wall(300, 7, GREEN, -0.3f);
    int bad = film(one, other, "layers_one_plane", 12, green);
    CHECK(bad == 0, "the second of two in one plane is seen in %d pixels", bad);
    bad = film(other, one, "layers_other_order", 12, red);
    CHECK(bad == 0, "in the other order, in %d pixels", bad);
    bad = film(one, over, "layers_over", 5, red);
    CHECK(bad == 0, "what lies over the wall is hidden in %d pixels", bad);
    bad = film(behind, one, "layers_behind", 5, green);
    CHECK(bad == 0, "what lies behind the wall is seen in %d pixels", bad);
    for (RenderMesh m : {one, other, over, behind})
        render_mesh_destroy(m);
}

void test_between() {
    auto a = frame_with({{1, 0}, {2, 100}, {3, 0}, {7, 1}, {7, 2}}, 0, 0);
    auto b = frame_with({{2, 110}, {1, 20}, {4, 5}, {3, 5000}, {7, 3}, {7, 4}}, 10, 0.2f);
    auto m = render::move_between(&a, b, 0.5f);
    CHECK(m.bones[0].m[3][0] == 105 && m.bones[1].m[3][0] == 10, "not paired by who they are: %f %f",
          m.bones[0].m[3][0], m.bones[1].m[3][0]);
    CHECK(m.bones[2].m[3][0] == 5, "something new was moved");
    CHECK(m.bones[3].m[3][0] == 5000, "a jump was drawn as a movement");
    CHECK(m.bones[4].m[3][0] == 3 && m.bones[5].m[3][0] == 4, "two of one name were moved");
    CHECK(m.paired == 2 && m.cut == 1 && m.unpaired == 3, "%u %u %u", m.paired, m.cut, m.unpaired);
    // A longer step makes the same distance slower.
    b.info.step_seconds = 1.0f;
    CHECK(render::move_between(&a, b, 0.5f).bones[3].m[3][0] == 2500, "the step's length is not used");
    b.info.step_seconds = 0;

    auto want = frame_with({}, 5, 0.1f);
    bool same = true;
    for (int c = 0; c < 4; c++)
        for (int r = 0; r < 4; r++)
            same &= std::fabs(m.cameras[0].view[c][r] - want.cameras[0].camera.view[c][r]) < 1e-4f;
    CHECK(same, "the camera is not half way");
    m = render::move_between(&a, b, 0);
    for (int c = 0; c < 4; c++)
        for (int r = 0; r < 4; r++)
            CHECK(std::fabs(m.cameras[0].view[c][r] - a.cameras[0].camera.view[c][r]) < 1e-4f,
                  "t 0 is not the frame before");
    m = render::move_between(&a, b, 1);
    CHECK(!memcmp(&m.cameras[0], &b.cameras[0].camera, sizeof m.cameras[0]) && m.bones[1].m[3][0] == 20,
          "t 1 is not the frame");

    auto away = frame_with({{1, 20}}, 3000);
    m = render::move_between(&a, away, 0.5f);
    CHECK(m.bones[0].m[3][0] == 20 && m.cut == 1, "things slid while the camera jumped");
    auto round = frame_with({{1, 20}}, 0, 2.5f);
    CHECK(render::move_between(&a, round, 0.5f).cut == 1, "a turn half round was drawn as a movement");
}

// The way things go along with the view: the weapon, the sky, and what the hand's turn does to both.
void test_view() {
    auto place = [](const render::Matrix &m, const RenderCamera &c, float out[3]) { // in the eye's space
        for (int r = 0; r < 3; r++)
            out[r] = c.view[0][r] * m.m[3][0] + c.view[1][r] * m.m[3][1] + c.view[2][r] * m.m[3][2] + c.view[3][r];
    };
    auto a = frame_with({{1, 0}, {2, 0}}, 0, 0), b = frame_with({{1, 0}, {2, 0}}, 30, 0.3f);
    auto hold = [&](render::Frame &f) { // the second thing 100 before the eye and 20 to its right
        const RenderCamera world = f.cameras[0].camera;
        const auto &v = world.view;
        render::Matrix &m = f.bones[1];
        float eye[3];
        for (int i = 0; i < 3; i++)
            eye[i] = -(v[i][0] * v[3][0] + v[i][1] * v[3][1] + v[i][2] * v[3][2]);
        for (int i = 0; i < 3; i++) {
            m.m[3][i] = eye[i] + v[i][0] * 20 + v[i][2] * 100;
            for (int c = 0; c < 3; c++)
                m.m[c][i] = v[i][c];
        }
        f.instances[1].in.follows = RENDER_WITH_VIEW;
        f.cameras.push_back({game_camera(), 2}); // the sky's
        render::SceneInstance sky = f.instances[0];
        sky.in.id.owner = 9;
        sky.in.camera = 1;
        sky.in.follows = RENDER_ROUND_THE_EYE;
        sky.first_bone = uint32_t(f.bones.size());
        render::Matrix s;
        memcpy(s.m, v, sizeof s.m);
        s.m[3][0] = s.m[3][1] = 0, s.m[3][2] = 500;
        f.bones.push_back(s);
        f.instances.push_back(sky);
    };
    hold(a);
    hold(b);
    for (render::Turn turn : {render::Turn{0, 0}, render::Turn{0.25f, -0.1f}})
        for (float t : {0.0f, 0.3f, 0.7f, 1.0f}) {
            auto m = render::move_between(&a, b, render::link_frames(&a, b), t, turn);
            float at[3];
            place(m.bones[1], m.cameras[0], at);
            CHECK(std::fabs(at[0] - 20) < 1e-3f && std::fabs(at[1]) < 1e-3f && std::fabs(at[2] - 100) < 1e-3f,
                  "the weapon is not still in the view at %g: %f %f %f", t, at[0], at[1], at[2]);
            bool same = true;
            for (int c = 0; c < 3; c++)
                for (int r = 0; r < 3; r++)
                    same &= std::fabs(m.bones[2].m[c][r] - m.cameras[0].view[c][r]) < 1e-4f;
            CHECK(same && std::fabs(m.bones[2].m[3][2] - 500) < 1e-3f, "the sky does not stand still at %g", t);
        }
    // What is ahead goes left when the view turns right, and down when it turns up; the eye stays.
    auto m = render::move_between(&a, b, render::link_frames(&a, b), 1, {0.1f, 0});
    float at[3];
    const auto &v = b.cameras[0].camera.view;
    render::Matrix ahead = b.bones[1];
    for (int i = 0; i < 3; i++)
        ahead.m[3][i] -= v[i][0] * 20;
    place(ahead, m.cameras[0], at);
    CHECK(std::fabs(at[0] + 100 * std::sin(0.1f)) < 1e-2f && std::fabs(at[2] - 100 * std::cos(0.1f)) < 1e-2f,
          "a turn to the right: %f %f %f", at[0], at[1], at[2]);
    m = render::move_between(&a, b, render::link_frames(&a, b), 1, {0, 0.1f});
    place(ahead, m.cameras[0], at);
    CHECK(std::fabs(at[1] - 100 * std::sin(0.1f)) < 1e-2f && std::fabs(at[0]) < 1e-3f, "a turn up: %f %f %f", at[0],
          at[1], at[2]);
    m = render::move_between(&a, b, render::link_frames(&a, b), 1, {0, 3});
    place(ahead, m.cameras[0], at);
    CHECK(std::fabs(at[1] - 100 * std::sin(1.0f)) < 1e-2f, "the view goes over: %f %f %f", at[0], at[1], at[2]);

    // Something fast is a jump the first time only; a bone that jumps cuts the whole.
    auto s0 = frame_with({{1, 0}}), s1 = frame_with({{1, 300}}), s2 = frame_with({{1, 600}}), s3 = frame_with({{1, 610}});
    s1.links = render::link_frames(&s0, s1);
    s2.links = render::link_frames(&s1, s2);
    s3.links = render::link_frames(&s2, s3);
    CHECK(s1.links.cut == 1 && s2.links.cut == 0 && s3.links.cut == 0, "fast things: %u %u %u", s1.links.cut,
          s2.links.cut, s3.links.cut);
    s1.cut = true;
    CHECK(render::link_frames(&s0, s1).unpaired == 1, "a frame that does not go on from the last was joined to it");

    // Turns: `angles` about z for each bone of one thing, which moves by 10 a step.
    auto turned = [](std::vector<float> angles, float x) {
        auto f = frame_with({{1, x}});
        f.bones.clear();
        for (float angle : angles) {
            render::Matrix bone{};
            bone.m[0][0] = bone.m[1][1] = 2 * std::cos(angle);
            bone.m[0][1] = 2 * std::sin(angle);
            bone.m[1][0] = -bone.m[0][1];
            bone.m[2][2] = -2; // (and mirrored)
            bone.m[3][0] = x;
            bone.m[3][3] = 1;
            f.bones.push_back(bone);
        }
        f.instances[0].in.bone_count = uint32_t(angles.size());
        return f;
    };
    auto shown = [](const render::Moved &moved, int bone) {
        const auto &t = moved.bones[size_t(bone)].m;
        CHECK(std::fabs(std::hypot(t[0][0], t[0][1]) - 2) < 1e-4f && std::fabs(t[2][2] + 2) < 1e-4f, "its size changed");
        return std::atan2(t[0][1], t[0][0]);
    };
    auto near_to = [](float is, float want) { return std::fabs(is - want) < 1e-3f; };
    // One fast limb of three goes round its arc; more than half of them is a jump, and so is a limb half round.
    auto limb = turned({0, 0, 1.6f}, 10), all = turned({0, 1.6f, 1.6f}, 10), far = turned({0, 0, 2.5f}, 10);
    auto still = turned({0, 0, 0}, 0);
    m = render::move_between(&still, limb, 0.25f);
    CHECK(m.cut == 0 && near_to(shown(m, 2), 0.4f) && m.bones[2].m[3][0] == 2.5f, "a fast limb: %f", shown(m, 2));
    CHECK(render::move_between(&still, all, 0.5f).cut == 1 && render::move_between(&still, far, 0.5f).cut == 1,
          "a new pose was drawn as a movement");
    // A thing of one bone that is turned anew each step moves with its new turn; one that spins evenly spins.
    auto w0 = turned({0}, 0), w1 = turned({1.2f}, 10), w2 = turned({2.4f}, 20), w3 = turned({0.9f}, 30);
    w1.links = render::link_frames(&w0, w1);
    w2.links = render::link_frames(&w1, w2);
    w3.links = render::link_frames(&w2, w3);
    m = render::move_between(&w0, w1, w1.links, 0.5f);
    CHECK(near_to(shown(m, 0), 1.2f) && m.bones[0].m[3][0] == 5, "turned anew: %f", shown(m, 0));
    m = render::move_between(&w1, w2, w2.links, 0.5f);
    CHECK(near_to(shown(m, 0), 1.8f) && m.bones[0].m[3][0] == 15, "a spin: %f", shown(m, 0));
    m = render::move_between(&w2, w3, w3.links, 0.5f);
    CHECK(near_to(shown(m, 0), 0.9f) && m.bones[0].m[3][0] == 25, "turned anew after a spin: %f", shown(m, 0));
}

// The clock that says what a picture shows: evenly, whatever the pictures' rate, and still when the game is.
void test_clock() {
    const double STEP = 1001.0 / 60000;
    for (double rate : {48.0, 60.0, 144.0, 239.76}) {
        render::FrameClock clock;
        srand(3);
        double shown = 0, worst = 0, last_when = 0;
        int step = 0, seen = 0, still = 0;
        for (int k = 0; k < int(rate * 6); k++) {
            double when = 100 + k / rate, now = when - 0.003;
            for (; 100 + step * STEP + 0.006 <= now; step++) { // (a frame takes 2 to 6 ms, and is there by then)
                auto f = std::make_shared<render::Frame>();
                f->serial = uint64_t(step + 1);
                double at = 100 + step * STEP;
                clock.add({f, nullptr, at, at + 0.002 + 0.004 * rand() / RAND_MAX});
            }
            auto s = clock.pick(when, now);
            if (k > rate) { // (after the first second)
                double moved = s.at - shown, passed = when - last_when;
                worst = std::max(worst, std::fabs(moved / passed - 1));
                still += moved <= 0;
                seen++;
                CHECK(when - s.at < 0.030, "%g ms behind", (when - s.at) * 1000);
            }
            shown = s.at;
            last_when = when;
        }
        CHECK(worst < 0.021 && !still, "at %g pictures a second: %g off, %d of %d stood still", rate, worst, still, seen);
    }
    // The game held, then going on: the pictures stand still, and do not go back or slide over the gap.
    render::FrameClock clock;
    auto add = [&](double at) {
        auto f = std::make_shared<render::Frame>();
        clock.add({f, nullptr, at, at + 0.003});
    };
    for (int i = 0; i < 20; i++)
        add(10 + i * STEP);
    double end = 10 + 19 * STEP;
    CHECK(clock.pick(11, 10.998).at == end && clock.pick(12, 11.998).t == 1, "a held game moves");
    add(12.0);
    auto s = clock.pick(12.005, 12.003);
    CHECK(s.at == end && s.t == 1, "the first frame after a hold slides: %g", s.at - end);
    s = clock.pick(12.030, 12.028);
    CHECK(s.at > 12.0 - STEP && s.at <= 12.0, "the first frame after a hold does not come: %g", s.at);
}

// ---- meshes ----

// A floor from 300 units off to `near_end`: cut at the eye, or left out for a corner behind it or too near.
void test_floor() {
    RenderCamera cam = game_camera();
    struct {
        float half, near_end;
        bool whole, early, seen, seen_strict;
    } cases[] = {{200, -100, false, false, true, false}, {200, -100, true, false, false, false},
                 {15, 10, false, true, true, false},     {15, 10, true, false, true, true},
                 {15, 10, true, true, false, false},     {15, 20, true, true, true, true},
                 {200, 20, true, true, false, false}}; // (the last: its near corners are over 2048 pixels to the side)
    for (bool strict : {false, true})
        for (auto &c : cases) {
            RenderVertex v[4]{};
            for (int i = 0; i < 4; i++) {
                v[i].position[0] = i & 1 ? c.half : -c.half;
                v[i].position[1] = 40.3f; // (the far edge covers samples of pixels whose middle is outside)
                v[i].position[2] = i & 2 ? c.near_end : 300;
                memcpy(v[i].colour, RED, sizeof v[i].colour);
            }
            const uint32_t index[6] = {0, 1, 2, 2, 1, 3};
            RenderMeshPart part{0, 6, 0, true};
            settings(strict, [&](RenderSettings &x) { x.samples = strict ? 1 : 4; });
            begin();
            RenderInstance in = instance_of(render_mesh_create(v, 4, index, 6, &part, 1), render_add_camera(&cam, 1));
            in.whole_triangles = c.whole;
            in.early_near = c.early;
            render_draw(&in);
            render_frame_end();
            Picture p = read("meshes_floor");
            int red = p.r(320, strict ? 168 : 336);
            if (!(strict ? c.seen_strict : c.seen)) { // not even along an edge
                red = 0;
                for (int y = 0; y < (strict ? 224 : 448); y++)
                    for (int x = 0; x < 640; x++)
                        red = std::max(red, p.r(x, y));
                CHECK(red == 0, "something is left of a floor that is not drawn: %d", red);
            }
            CHECK((red > 100) == (strict ? c.seen_strict : c.seen), "floor to %g, whole %d, early %d, strict %d: %d",
                  c.near_end, c.whole, c.early, strict, red);
        }
}

// Textures laid without depth (flat_texture). The PS2 bends them the more, the larger a triangle is; the same surface cut
// into many small ones shows where they belong, with its rule. That is what the normal picture has to look like, light
// and all: a layer of light whose texture is bright at one end adds up another amount when it is bent.
void test_bent() {
    RenderCamera cam = game_camera();
    std::vector<uint32_t> ramp(256 * 256);
    for (uint32_t i = 0; i < ramp.size(); i++)
        ramp[i] = rgba(i & 255, i >> 8, (i & 255) * (i >> 8) / 255, 128);
    const RenderTexture tex = render_texture_rgba(ramp.data(), 256, 256);
    // A slanted sheet, five times as far at one side as at the other, of cells x cells squares
    const auto sheet = [&](int cells) {
        std::vector<RenderVertex> v;
        std::vector<uint32_t> index;
        for (int y = 0; y <= cells; y++)
            for (int x = 0; x <= cells; x++) {
                RenderVertex q{};
                q.uv[0] = 0.05f + 0.9f * x / cells;
                q.uv[1] = 0.05f + 0.9f * y / cells;
                q.uv[2] = 1;
                q.position[0] = -150 + 500.0f * x / cells;
                q.position[1] = -100 + 200.0f * y / cells;
                q.position[2] = 300 + 1200.0f * x / cells;
                q.colour[0] = q.colour[1] = q.colour[2] = q.colour[3] = 128;
                v.push_back(q);
                if (const uint32_t i = uint32_t(v.size() - 1), row = uint32_t(cells + 1); x < cells && y < cells)
                    index.insert(index.end(), {i, i + 1, i + row, i + row, i + 1, i + row + 1});
            }
        RenderMeshPart part{0, uint32_t(index.size()), tex, false};
        return render_mesh_create(v.data(), uint32_t(v.size()), index.data(), uint32_t(index.size()), &part, 1);
    };
    const RenderMesh whole = sheet(1), cut = sheet(48);
    const auto draw = [&](RenderMesh mesh, bool bent, const char *name) {
        settings(false, [&](RenderSettings &x) { x.bent_textures = bent; });
        begin(20, 20, 20);
        RenderInstance in = instance_of(mesh, render_add_camera(&cam, 1));
        in.flat_texture = true;
        in.state.blend = RENDER_ADD;
        render_draw(&in);
        render_frame_end();
        return read(name);
    };
    const Picture truth = draw(cut, true, "bent_truth"), normal = draw(whole, false, "bent_normal"),
                  ps2 = draw(whole, true, "bent_ps2");
    const auto against = [&](const Picture &p, double &off, double &light) {
        off = light = 0;
        for (int y = 0; y < p.h; y++)
            for (int x = 0; x < p.w; x++) {
                const int by[3] = {p.r(x, y) - truth.r(x, y), p.g(x, y) - truth.g(x, y), p.b(x, y) - truth.b(x, y)};
                off += std::max({std::abs(by[0]), std::abs(by[1]), std::abs(by[2])}) > 6;
                light += by[0] + by[1] + by[2];
            }
        off *= 100.0 / (p.w * p.h);
        light /= 3.0 * p.w * p.h;
    };
    double off, light;
    against(normal, off, light);
    CHECK(off < 0.5 && std::fabs(light) < 0.2, "textures with depth: %.2f%% of the picture off, light %+.2f", off, light);
    against(ps2, off, light);
    CHECK(off > 10 && std::fabs(light) > 1, "bent as on the PS2: only %.2f%% off, light %+.2f", off, light);
    printf("bent as on the PS2: %.1f%% of the picture off, light %+.2f\n", off, light);
}

void test_meshes() {
    test_floor();
    test_bent();
    settings(true);
    RenderCamera cam = game_camera();

    // Which pixels: a rectangle from 100,50 to 200,100 covers exactly 100..199, 50..99, as on the GS.
    RenderMesh red = screen_quad(100, 50, 200, 100, 1000, RED), green = screen_quad(150, 50, 250, 100, 1000, GREEN);
    RenderMesh nearer = screen_quad(120, 60, 140, 70, 900, BLUE), further = screen_quad(120, 80, 140, 90, 1100, BLUE);
    begin(10, 20, 30);
    RenderCameraId c = render_add_camera(&cam, 1);
    for (RenderMesh m : {red, green, nearer, further}) {
        RenderInstance in = instance_of(m, c);
        render_draw(&in);
    }
    render_frame_end();
    Picture p = read("meshes_order");
    CHECK_RGB(p, 100, 50, 200, 0, 0, 0);
    CHECK_RGB(p, 149, 99, 200, 0, 0, 0);
    CHECK_RGB(p, 99, 50, 10, 20, 30, 0);
    CHECK_RGB(p, 100, 49, 10, 20, 30, 0);
    CHECK_RGB(p, 120, 100, 10, 20, 30, 0);
    CHECK_RGB(p, 160, 75, 200, 0, 0, 0); // equal depth, GREATER: the first drawn stays
    CHECK_RGB(p, 220, 75, 0, 200, 0, 0);
    CHECK_RGB(p, 130, 65, 0, 0, 200, 0);
    CHECK_RGB(p, 130, 85, 200, 0, 0, 0);

    // The same in GEQUAL: the last one.
    begin();
    c = render_add_camera(&cam, 1);
    RenderInstance in = instance_of(red, c);
    render_draw(&in);
    in = instance_of(green, c);
    in.state.depth = RENDER_DEPTH_GEQUAL;
    render_draw(&in);
    // A bias puts something behind in front, and a hidden bone draws nothing.
    in = instance_of(further, c);
    in.z_bias = 4000000;
    render_draw(&in);
    uint8_t hidden = 1;
    in = instance_of(nearer, c);
    in.hidden_bones = &hidden;
    render_draw(&in);
    render_frame_end();
    p = read("meshes_gequal");
    CHECK_RGB(p, 160, 75, 0, 200, 0, 0);
    CHECK_RGB(p, 130, 85, 0, 0, 200, 0);
    CHECK_RGB(p, 130, 65, 200, 0, 0, 0);

    // Light: the VU1 programs' formula, worked out here again.
    RenderLights lights{};
    const float dir[3][3] = {{0.3f, 0.1f, -0.5f}, {0.7f, -0.7f, 0}, {0, 0, 0.9f}}; // a row a light
    const float col[4][3] = {{90, 10, 5}, {200, 0, 0}, {0, 0, 200}, {20, 30, 40}};
    for (int l = 0; l < 3; l++)
        for (int k = 0; k < 3; k++) {
            lights.direction[k][l] = dir[l][k];
            lights.colour[l][k] = col[l][k] / 100;
        }
    for (int k = 0; k < 3; k++)
        lights.colour[3][k] = col[3][k] / 100;
    in = instance_of(red, 0);
    RenderMesh grey = screen_quad(100, 50, 200, 100, 1000, GREY);
    begin();
    in = instance_of(grey, render_add_camera(&cam, 1));
    in.shade = RENDER_SHADE_LIT;
    in.lights = &lights;
    in.point_light[0] = (150 - 320) * 1000.0f / 512; // before the rectangle's middle, 300 away
    in.point_light[1] = (75 - 112) * 1000.0f / 256;
    in.point_light[2] = 700;
    in.point_light[3] = 600;
    in.point_colour[0] = 30;
    in.point_colour[2] = 80;
    render_draw(&in);
    render_frame_end();
    p = read("meshes_lit");
    double want[2][3];
    for (int corner = 0; corner < 2; corner++) {
        double x = (corner ? 200 : 100), dx = (x - 150) * 1000 / 512, dy = -25 * 1000.0 / 256;
        double part = 1 - std::sqrt(dx * dx + dy * dy + 300.0 * 300) / 600;
        for (int k = 0; k < 3; k++) {
            double v = col[3][k] / 100;
            for (int l = 0; l < 3; l++)
                v += std::max(0.0, -double(dir[l][2])) * col[l][k] / 100;
            want[corner][k] = v * GREY[k] + part * (k == 0 ? 30 : k == 2 ? 80 : 0);
        }
    }
    CHECK_RGB(p, 100, 50, want[0][0], want[0][1], want[0][2], 1.5);
    CHECK_RGB(p, 199, 99, want[1][0], want[1][1], want[1][2], 1.5);

    // Fog: F = a + b / w, both ways of working it out.
    for (bool strict : {true, false}) {
        settings(strict);
        RenderFrameInfo info{};
        info.fog_colour[1] = 250;
        render_frame_begin(&info);
        in = instance_of(red, render_add_camera(&cam, 1));
        in.state.fog = true;
        in.fog[0] = 20;
        in.fog[1] = 100000;
        render_draw(&in);
        render_frame_end();
        p = read("meshes_fog");
        double f = 120 / 255.0;
        CHECK_RGB(p, 150, strict ? 75 : 150, 200 * f, 250 * (1 - f), 0, 1.6);
    }

    // A floor that reaches behind the eye: the PS2 leaves it out, the PC cuts it at the eye.
    RenderVertex v[3]{};
    const float at[3][3] = {{-50000, 100, 3000}, {50000, 100, 3000}, {0, 100, -3000}};
    for (int i = 0; i < 3; i++) {
        memcpy(v[i].position, at[i], sizeof at[i]);
        memcpy(v[i].colour, GREEN, sizeof GREEN);
        v[i].uv[2] = 1;
    }
    uint32_t index[3] = {0, 1, 2};
    RenderMeshPart part{0, 3, 0, false};
    RenderMesh floor_mesh = render_mesh_create(v, 3, index, 3, &part, 1);
    for (bool strict : {true, false}) {
        settings(strict);
        begin();
        in = instance_of(floor_mesh, render_add_camera(&cam, 1));
        render_draw(&in);
        render_frame_end();
        p = read(strict ? "meshes_floor_strict" : "meshes_floor");
        CHECK(p.g(p.w / 2, p.h - 2) == (strict ? 0 : 200), "the floor %s: %d", strict ? "is drawn" : "is missing",
              p.g(p.w / 2, p.h - 2));
        CHECK(p.g(p.w / 2, p.h / 4) == 0, "the floor is above the horizon");
    }

    // A shaded, slanted wall: linear on the screen as the GS has it, or in its own plane.
    RenderVertex wall[4]{};
    for (int i = 0; i < 4; i++) {
        float w = i & 1 ? 3000 : 1000;
        wall[i].position[0] = ((i & 1 ? 500 : 100) - 320) * w / 512;
        wall[i].position[1] = ((i & 2 ? 200 : 20) - 112) * w / 256;
        wall[i].position[2] = w;
        wall[i].colour[0] = i & 1 ? 240 : 0;
        wall[i].colour[3] = 128;
        wall[i].uv[2] = 1;
    }
    const uint32_t wall_index[6] = {0, 1, 2, 2, 1, 3};
    RenderMeshPart wall_part{0, 6, 0, false};
    RenderMesh wall_mesh = render_mesh_create(wall, 4, wall_index, 6, &wall_part, 1);
    for (bool strict : {true, false}) {
        settings(strict, [](RenderSettings &s) { s.width = 640, s.height = 224; });
        begin();
        in = instance_of(wall_mesh, render_add_camera(&cam, 1));
        render_draw(&in);
        render_frame_end();
        p = read("meshes_wall");
        CHECK(near(p.r(300, 112), strict ? 120 : 60, 1.5), "the wall's middle: %d", p.r(300, 112));
    }

    // Projected and environment textures: where the shadow blob and the sphere map read.
    settings(true);
    uint32_t four[4] = {rgba(255, 0, 0, 128), rgba(0, 255, 0, 128), rgba(0, 0, 255, 128), rgba(255, 255, 255, 128)};
    RenderTexture tex = render_texture_rgba(four, 2, 2);
    RenderMesh flat = screen_quad(100, 50, 200, 100, 1000, GREY, tex);
    begin();
    in = instance_of(flat, render_add_camera(&cam, 1));
    in.shade = RENDER_SHADE_PROJECTED;
    in.clamp_texture = true;
    float left = (100 - 320) * 1000.0f / 512, top = (50 - 112) * 1000.0f / 256;
    in.projection[0][0] = 512 / (100 * 1000.0f); // world x across the rectangle to 0..1, y the other way up
    in.projection[1][1] = -256 / (50 * 1000.0f);
    in.projection[3][0] = -left * in.projection[0][0];
    in.projection[3][1] = 1 - top * in.projection[1][1];
    for (float &t : in.tint)
        t = 128;
    render_draw(&in);
    render_frame_end();
    p = read("meshes_projected");
    CHECK_RGB(p, 110, 60, 0, 0, 255, 0);
    CHECK_RGB(p, 190, 60, 255, 255, 255, 0);
    CHECK_RGB(p, 110, 90, 255, 0, 0, 0);
    CHECK_RGB(p, 190, 90, 0, 255, 0, 0);

    // The sphere map: s, t from the eye's reflection about the normal; alpha half the fog's F.
    float bent[3] = {0.6f, 0, -0.8f};
    RenderVertex e[4]{};
    for (int i = 0; i < 4; i++) {
        e[i].position[0] = ((i & 1 ? 200 : 100) - 320) * 1000.0f / 512;
        e[i].position[1] = ((i & 2 ? 100 : 50) - 112) * 1000.0f / 256;
        e[i].position[2] = 1000;
        memcpy(e[i].normal, bent, sizeof bent);
        memcpy(e[i].uv, bent, sizeof bent);
        memcpy(e[i].colour, GREY, sizeof GREY);
    }
    std::vector<uint32_t> ramp(256 * 256);
    for (uint32_t i = 0; i < ramp.size(); i++)
        ramp[i] = rgba(i & 255, i >> 8, 128, 128);
    const uint32_t quad[6] = {0, 1, 2, 2, 1, 3};
    RenderMeshPart mirror{0, 6, render_texture_rgba(ramp.data(), 256, 256), true};
    RenderMesh ball = render_mesh_create(e, 4, quad, 6, &mirror, 1);
    RenderLights plain{};
    plain.colour[3][0] = plain.colour[3][1] = plain.colour[3][2] = 1.28f;
    begin(0, 0, 200);
    in = instance_of(ball, render_add_camera(&cam, 1));
    in.shade = RENDER_SHADE_ENVIRONMENT;
    in.lights = &plain;
    in.state.blend = RENDER_OVER;
    in.fog[0] = 128;
    in.environment_eye[2] = -1;
    render_draw(&in);
    render_frame_end();
    p = read("meshes_environment");
    {
        double d = 2 * 0.8, r[3] = {d * bent[0], 0, d * bent[2] + 1 + 1}; // 2 (e.n) n - e, and 1 to z
        double k = 0.5 / std::sqrt(r[0] * r[0] + r[2] * r[2]);
        double sx = std::floor((r[0] * k + 0.5) * 256), sy = 128, a = 0.5;
        CHECK_RGB(p, 150, 75, sx * 1.0 * a, sy * 76 / 128.0 * a, 25 * a + 200 * (1 - a), 2);
    }

    // An update keeps the shape and changes the vertices; the frame before keeps what it had.
    for (auto &q : v)
        memcpy(q.colour, BLUE, sizeof BLUE);
    v[0].position[0] = -5000; // (inside what the PS2 can draw)
    v[1].position[0] = 5000;
    v[2].position[2] = 200;
    render_mesh_update(floor_mesh, v, 3);
    begin();
    in = instance_of(floor_mesh, render_add_camera(&cam, 1));
    render_draw(&in);
    render_mesh_destroy(floor_mesh);
    render_frame_end();
    p = read("meshes_update");
    CHECK_RGB(p, 320, 200, 0, 0, 200, 0);
}

// ---- blends: each formula of the census, over a known frame ----

void test_blends() {
    settings(true);
    RenderCamera cam = game_camera();
    const double cd[3] = {120, 60, 200};
    const float cs[4] = {100, 150, 40, 96};
    RenderMesh m = screen_quad(0, 0, 640, 224, 1000, cs);
    struct {
        RenderBlend blend;
        float fix;
        std::function<double(double, double)> f;
    } all[] = {
        {RENDER_OPAQUE, 0, [](double s, double) { return s; }},
        {RENDER_OVER, 0, [](double s, double d) { return s * 0.75 + d * 0.25; }},
        {RENDER_ADD, 0, [](double s, double d) { return d + s * 0.75; }},
        {RENDER_ADD_FIX, 1.25f, [](double s, double d) { return d + s * 1.25; }},
        {RENDER_SUBTRACT, 0, [](double s, double d) { return d - s * 0.75; }},
        {RENDER_MIX_FIX, 0.25f, [](double s, double d) { return s * 0.75 + d * 0.25; }},
    };
    for (auto &b : all) {
        double want[3];
        for (int k = 0; k < 3; k++)
            want[k] = std::min(255.0, std::max(0.0, b.f(cs[k], cd[k])));
        begin(uint8_t(cd[0]), uint8_t(cd[1]), uint8_t(cd[2]));
        RenderInstance in = instance_of(m, render_add_camera(&cam, 1));
        in.state.blend = b.blend;
        in.state.fix = b.fix;
        render_draw(&in);
        render_frame_end();
        Picture p = read("blends");
        CHECK_RGB(p, 300, 100, want[0], want[1], want[2], 1.01);
        begin(uint8_t(cd[0]), uint8_t(cd[1]), uint8_t(cd[2]));
        RenderStyle2d s = style_of(b.blend);
        s.fix = b.fix;
        sprite(s, 10, 10, 600, 200, 100, 150, 40, 96);
        render_frame_end();
        p = read("blends_2d");
        CHECK_RGB(p, 300, 100, want[0], want[1], want[2], 1.01);
        CHECK_RGB(p, 5, 100, cd[0], cd[1], cd[2], 0);
    }

    // Alpha above 1.0: the GS's Cs A + Cd (1 - A), also where Cs A is past 1; and at 1.0 and below in the same draw.
    uint32_t bright[2] = {rgba(128, 128, 128, 200), rgba(128, 128, 128, 64)};
    RenderTexture tex = render_texture_rgba(bright, 2, 1);
    const float of[3] = {50, 200, 100}, under[3] = {20, 240, 100}, full_colour[4] = {of[0], of[1], of[2], 128};
    for (bool strict : {false, true}) {
        settings(strict);
        RenderCamera cam = game_camera();
        begin(uint8_t(under[0]), uint8_t(under[1]), uint8_t(under[2]));
        RenderStyle2d s = style_of(RENDER_ADD, tex);
        s.nearest = true;
        sprite(s, 0, 0, 100, 50, of[0], of[1], of[2], 128);
        s.blend = RENDER_OVER;
        sprite(s, 200, 0, 300, 50, of[0], of[1], of[2], 128);
        RenderInstance in = instance_of(screen_quad(200, 100, 300, 150, 1000, full_colour, tex), render_add_camera(&cam, 1));
        in.state.blend = RENDER_OVER;
        render_draw(&in);
        // (what the first part draws hides a second quad behind it, from all three draws)
        in = instance_of(screen_quad(200, 100, 300, 150, 1100, full_colour, tex), in.camera);
        in.state.blend = RENDER_OVER;
        render_draw(&in);
        render_frame_end();
        Picture p = read("blends_above_one");
        int lines = strict ? 1 : 2;
        double add[3], over[3], half[3];
        for (int k = 0; k < 3; k++) {
            add[k] = std::min(under[k] + of[k] * 200 / 128.0, 255.0);
            over[k] = std::min(of[k] * 200 / 128.0 - under[k] * 72 / 128.0, 255.0);
            half[k] = (of[k] + under[k]) / 2;
        }
        CHECK_RGB(p, 25, 25 * lines, add[0], add[1], add[2], 1.01);
        for (int y : {25, 125}) {
            CHECK_RGB(p, 220, y * lines, over[0], over[1], over[2], 1.51);
            CHECK_RGB(p, 280, y * lines, half[0], half[1], half[2], 1.51);
        }
    }

    // Many faint layers added: 2 of a texel by a colour of 110 is 1.7, which the GS cuts off to 1 each time.
    uint32_t faint[1] = {rgba(2, 2, 2, 128)};
    RenderTexture glow = render_texture_rgba(faint, 1, 1);
    for (bool strict : {false, true}) {
        settings(strict);
        begin(10, 10, 10);
        for (int i = 0; i < 40; i++)
            sprite(style_of(RENDER_ADD, glow), 0, 0, 640, 224, 110, 110, 110, 128);
        render_frame_end();
        CHECK_RGB(read("blends_faint"), 300, 100, 50, 50, 50, 0);
    }

    // Holes: cut, drawn, and colour without depth.
    settings(true);
    uint32_t two[2] = {rgba(128, 128, 128, 128), rgba(128, 128, 128, 255)};
    RenderTexture holed = render_texture_rgba(two, 2, 1);
    const float full[4] = {200, 0, 0, 128};
    RenderMesh front = screen_quad(0, 0, 640, 224, 1000, full, holed), back = screen_quad(0, 0, 640, 224, 2000, GREEN);
    for (RenderHoles h : {RENDER_HOLES_CUT, RENDER_HOLES_DRAWN, RENDER_HOLES_KEEP_DEPTH}) {
        begin(0, 0, 50);
        RenderCameraId c = render_add_camera(&cam, 1);
        RenderInstance in = instance_of(front, c);
        in.state.holes = h;
        in.state.blend = RENDER_ADD_FIX;
        in.state.fix = 1;
        render_draw(&in);
        in = instance_of(back, c);
        in.state.blend = RENDER_ADD_FIX;
        in.state.fix = 1;
        render_draw(&in);
        render_frame_end();
        Picture p = read("blends_holes");
        CHECK_RGB(p, 100, 100, 200, 0, 50, 0);
        if (h == RENDER_HOLES_CUT)
            CHECK_RGB(p, 500, 100, 0, 200, 50, 0);
        else if (h == RENDER_HOLES_DRAWN)
            CHECK_RGB(p, 500, 100, 200, 0, 50, 0);
        else
            CHECK_RGB(p, 500, 100, 200, 200, 50, 0);
    }
}

// A cut-out's edge: with samples it is smooth and where it was.
void test_cut_outs() {
    std::vector<uint32_t> half(64, rgba(200, 200, 200, 128));
    for (size_t x = 32; x < 64; x++)
        half[x] = rgba(200, 200, 200, 255);
    RenderTexture tex = render_texture_rgba(half.data(), 64, 1);
    const float white[4] = {128, 128, 128, 128};
    RenderCamera cam = game_camera();
    // (one texel is 10 pixels here; and at the quarter of the size, 2.5 of them a pixel: the smaller copies)
    for (float wide : {640.0f, 25.6f}) {
        double edge[2];
        for (int samples : {1, 4}) {
            settings(false, [&](RenderSettings &x) { x.width = 640, x.height = 448, x.samples = samples, x.anisotropy = 16; });
            double sum = 0;
            int between = 0;
            for (int step = 0; step < 8; step++) { // (moved by an eighth of a pixel each time)
                RenderVertex v[4]{};
                for (int i = 0; i < 4; i++) {
                    v[i].position[0] = (float(step) / 8 + (i & 1 ? wide : 0) - 320) * 1000 / 512;
                    v[i].position[1] = ((i & 2 ? 224.0f : 0.0f) - 112) * 1000 / 256;
                    v[i].position[2] = 1000;
                    v[i].uv[0] = float(i & 1);
                    v[i].uv[2] = 1;
                    memcpy(v[i].colour, white, sizeof white);
                }
                const uint32_t index[6] = {0, 1, 2, 2, 1, 3};
                RenderMeshPart part{0, 6, tex, false};
                RenderMesh mesh = render_mesh_create(v, 4, index, 6, &part, 1);
                begin();
                RenderInstance in = instance_of(mesh, render_add_camera(&cam, 1));
                in.state.holes = RENDER_HOLES_CUT;
                in.clamp_texture = true;
                render_draw(&in);
                render_frame_end();
                Picture p = read("cut_outs");
                for (int x = 0; x < 640; x++) {
                    sum += p.r(x, 200) / 200.0;
                    between += p.r(x, 200) > 20 && p.r(x, 200) < 180 && x > 3;
                }
                render_mesh_destroy(mesh);
            }
            edge[samples > 1] = sum / 8;
            CHECK(samples > 1 ? between >= 4 : between == 0, "%d samples: %d of 8 edges are smooth", samples, between);
        }
        // (from the full size: solid to the middle of the first hole)
        double want = 32.5 * wide / 64;
        CHECK(near(edge[0], want, 0.6) && near(edge[1], want, 0.6), "at %.0f: the edge at %.2f and %.2f, not %.2f", wide,
              edge[0], edge[1], want);
    }
}

// ---- flat: the 2D, wide pictures, captures ----

void test_flat() {
    // One texel a pixel, exactly, in both ways of sampling.
    std::vector<uint32_t> noise(64 * 32);
    srand(9);
    for (auto &c : noise)
        c = rgba(uint32_t(rand() & 255), uint32_t(rand() & 255), uint32_t(rand() & 255), 128);
    RenderTexture tex = render_texture_rgba(noise.data(), 64, 32);
    for (bool strict : {true, false}) {
        settings(strict, [](RenderSettings &s) { s.width = 640, s.height = 224; });
        begin();
        sprite(style_of(RENDER_OPAQUE, tex), 100, 40, 164, 72, 128, 128, 128, 128);
        render_frame_end();
        Picture p = read("flat_texels");
        int wrong = 0;
        for (int y = 0; y < 32; y++)
            for (int x = 0; x < 64; x++)
                wrong += (p.at(100 + x, 40 + y) & 0xFFFFFF) != (noise[size_t(y) * 64 + x] & 0xFFFFFF);
        CHECK(!wrong, "%d of 2048 texels are not their pixel's (%s)", wrong, strict ? "strict" : "default");
        CHECK_RGB(p, 99, 50, 0, 0, 0, 0);
        CHECK_RGB(p, 164, 50, 0, 0, 0, 0);
    }

    // The GS's bilinear in strict, and in both a hole's hidden colour kept out of the picture by default.
    uint32_t pair[2] = {rgba(0, 0, 0, 128), rgba(160, 160, 160, 128)},
             hole[2] = {rgba(100, 0, 0, 128), rgba(0, 255, 0, 255)};
    RenderTexture soft = render_texture_rgba(pair, 2, 1), holed = render_texture_rgba(hole, 2, 1);
    for (bool strict : {true, false}) {
        settings(strict, [](RenderSettings &s) { s.width = 640, s.height = 224; });
        begin();
        RenderStyle2d s = style_of(RENDER_OPAQUE, soft);
        s.nearest = false;
        s.clamp_texture = true;
        sprite(s, 0, 0, 256, 100, 128, 128, 128, 128);
        s.texture = holed;
        s.cut_holes = true;
        sprite(s, 300, 0, 556, 100, 128, 128, 128, 128);
        render_frame_end();
        Picture p = read("flat_bilinear");
        for (int x : {10, 70, 100, 128, 170, 250}) {
            double u = (x + (strict ? 0 : 0.5)) / 256.0 * 2 - 0.5;
            u = std::min(1.0, std::max(0.0, strict ? std::floor(u * 16) / 16 : u));
            CHECK(near(p.r(x, 50), u * 160, 1.01), "bilinear at %d: %d, not %.1f", x, p.r(x, 50), u * 160);
        }
        CHECK(p.r(550, 50) == 0 && p.g(550, 50) == 0, "a hole is drawn");
        CHECK(p.r(428, 50) >= 49 && (p.g(428, 50) > 100) == strict, "the hole's colour shows: %d %d", p.r(428, 50),
              p.g(428, 50));
    }

    // `smooth`: its own texels at its own size, though the game's numbers lie a little inside them; nothing of what is
    // around the part shown; no rim of what alpha 0 hides.
    std::vector<uint32_t> sheet(16 * 16, rgba(255, 0, 255, 128));
    for (int y = 4; y < 12; y++)
        for (int x = 4; x < 12; x++)
            sheet[size_t(y) * 16 + x] = rgba(0, uint32_t(x * 16), uint32_t(y * 16), 128);
    RenderTexture atlas = render_texture_rgba(sheet.data(), 16, 16);
    const uint32_t rim[2] = {rgba(200, 200, 200, 128), rgba(0, 0, 0, 0)};
    RenderTexture faded = render_texture_rgba(rim, 2, 1);
    for (int scale : {1, 5}) {
        settings(false, [&](RenderSettings &x) { x.width = 640 * scale, x.height = 448 * scale, x.samples = 4; });
        begin(100, 100, 100);
        RenderStyle2d s = style_of(RENDER_OPAQUE, atlas);
        s.smooth = true;
        RenderPoint2d corners[2] = {{20, 10, 4.13f / 16, 4.0f / 16, 1, {128, 128, 128, 128}},
                                    {28, 14, 11.87f / 16, 11.99f / 16, 1, {128, 128, 128, 128}}};
        render_sprite(&s, corners);
        s.blend = RENDER_OVER;
        s.texture = faded;
        sprite(s, 100, 10, 200, 20, 128, 128, 128, 128);
        render_frame_end();
        Picture p = read("flat_smooth");
        for (int y = 0; y < 8; y++)
            for (int x = 0; x < 8; x++)
                CHECK_RGB(p, (20 + x) * scale + scale / 2, (20 + y) * scale + scale / 2, 0, (4 + x) * 16, (4 + y) * 16,
                          1.01);
        int stray = 0, dark = 0;
        for (int y = 20 * scale; y < 28 * scale; y++)
            for (int x = 20 * scale; x < 28 * scale; x++)
                stray += p.r(x, y) > 0;
        for (int x = 100 * scale; x < 200 * scale; x++)
            dark += p.r(x, 30 * scale) < 99;
        CHECK(!stray && !dark, "at %dx: %d pixels of what is around, %d of the hidden colour", scale, stray, dark);
    }

    // The half line of an odd field.
    settings(true);
    begin(0, 0, 0, true);
    sprite(style_of(RENDER_OPAQUE), 100, 40.5f, 200, 80.5f, 255, 255, 255, 128);
    render_frame_end();
    Picture p = read("flat_half_line");
    CHECK(p.r(150, 40) == 255 && p.r(150, 39) == 0 && p.r(150, 79) == 255 && p.r(150, 80) == 0, "the half line is off");

    // A kept frame keeps its own half line, also when it is drawn first for a later picture.
    begin(0, 0, 0, true);
    sprite(style_of(RENDER_OPAQUE), 100, 40.5f, 200, 80.5f, 255, 255, 255, 128);
    render_capture();
    render_frame_end();
    begin();
    RenderStyle2d kept = style_of(RENDER_OPAQUE, render_last_capture());
    kept.nearest = true;
    sprite(kept, 0, 0, 640, 224, 128, 128, 128, 128);
    render_frame_end();
    p = read("flat_half_line_kept");
    CHECK(p.r(150, 40) == 255 && p.r(150, 39) == 0 && p.r(150, 79) == 255 && p.r(150, 80) == 0,
          "a kept frame's half line is off");

    // A wide picture: the middle keeps its shape, the edges hold theirs, a fade covers all of it.
    settings(false, [](RenderSettings &s) { s.aspect = 16 / 9.0f, s.width = 1280, s.height = 720; });
    CHECK(std::fabs(render_view_widening() - 4 / 3.0f) < 1e-5f, "widening %f", render_view_widening());
    RenderCamera cam = game_camera();
    RenderMesh box = screen_quad(280, 72, 360, 152, 1000, RED);
    begin();
    RenderInstance in = instance_of(box, render_add_camera(&cam, 1));
    render_draw(&in);
    RenderStyle2d s = style_of(RENDER_OPAQUE);
    s.anchor = RENDER_ANCHOR_LEFT;
    sprite(s, 0, 0, 40, 20, 0, 255, 0, 128);
    s.anchor = RENDER_ANCHOR_RIGHT;
    sprite(s, 600, 0, 640, 20, 0, 0, 255, 128);
    sprite(style_of(RENDER_OPAQUE), 0, 200, 40, 224, 255, 255, 0, 128);
    sprite(style_of(RENDER_ADD), 0, 0, 640, 224, 16, 16, 16, 128);
    render_frame_end();
    p = read("flat_wide");
    // 640 across is 960 of the 1280, 160 at each side.
    CHECK_RGB(p, 640, 360, 216, 16, 16, 1);
    CHECK_RGB(p, 640 - 58, 360, 216, 16, 16, 1);
    CHECK_RGB(p, 640 - 62, 360, 16, 16, 16, 1);
    CHECK_RGB(p, 1, 10, 16, 255, 16, 1);
    CHECK_RGB(p, 58, 10, 16, 255, 16, 1);
    CHECK_RGB(p, 62, 10, 16, 16, 16, 1);
    CHECK_RGB(p, 1278, 10, 16, 16, 255, 1);
    CHECK_RGB(p, 158, 700, 16, 16, 16, 1);
    CHECK_RGB(p, 162, 700, 255, 255, 16, 1);

    // The sides' own area: no wider than its shape or the picture, and never narrower than 4:3
    for (float area : {4 / 3.0f, 1.5f, 16 / 9.0f, 3.0f, 1.0f}) {
        settings(false, [&](RenderSettings &x) { x.aspect = 16 / 9.0f, x.width = 1280, x.height = 720, x.side_area = area; });
        begin();
        s = style_of(RENDER_OPAQUE);
        s.anchor = RENDER_ANCHOR_LEFT;
        sprite(s, 0, 0, 40, 20, 0, 255, 0, 128);
        s.anchor = RENDER_ANCHOR_RIGHT;
        sprite(s, 600, 0, 640, 20, 0, 0, 255, 128);
        render_frame_end();
        p = read("flat_side_area");
        const int in = 640 - int(720 * std::clamp(area, 4 / 3.0f, 16 / 9.0f) / 2 + 0.5f);
        CHECK((!in || !p.g(in - 2, 10)) && p.g(in + 2, 10) == 255 && p.g(in + 58, 10) == 255 && !p.g(in + 62, 10),
              "the left is not %d in with an area of %.2f", in, area);
        CHECK((!in || !p.b(1281 - in, 10)) && p.b(1277 - in, 10) == 255 && p.b(1221 - in, 10) == 255 && !p.b(1217 - in, 10),
              "the right is not %d in with an area of %.2f", in, area);
    }

    // Another field of view: a sprite at a place of the world stays on what is there; the rest of the 2D does not move;
    // and a frame that asks for the game's own view is drawn with it.
    RenderMesh there = screen_quad(480, 40, 520, 60, 1000, RED);
    for (int own = 0; own < 2; own++) {
        settings(false, [](RenderSettings &x) {
            x.aspect = 16 / 9.0f, x.width = 1280, x.height = 720, x.fov_scale = 1.5f;
        });
        begin();
        in = instance_of(there, render_add_camera(&cam, 1));
        render_draw(&in);
        s = style_of(RENDER_ADD);
        s.anchor = RENDER_ANCHOR_WORLD;
        sprite(s, 480, 40, 520, 60, 0, 100, 0, 128);
        s.anchor = RENDER_ANCHOR_MIDDLE;
        sprite(s, 480, 40, 520, 60, 0, 0, 100, 128);
        if (own)
            render_use_game_fov();
        render_frame_end();
        p = read(own ? "flat_own_view" : "flat_in_world");
        uint32_t both = 0, apart = 0, blue = 0;
        for (int y = 0; y < 720; y++)
            for (int x = 0; x < 1280; x++) {
                both += p.r(x, y) > 100 && p.g(x, y) > 50;
                apart += (p.r(x, y) > 100) != (p.g(x, y) > 50);
                blue += p.b(x, y) > 50;
            }
        // 40x20 of 640x224 is 60 by 64.3 of these pixels
        const float size = own ? 60 * 64.3f : 40 * 42.9f;
        CHECK(std::fabs(both - size) < size / 20, "both on %u pixels, not %f", both, size);
        CHECK(apart < 200, "apart on %u pixels", apart);
        CHECK(std::fabs(blue - 60 * 64.3f) < 200, "the 2D is on %u pixels", blue);
        CHECK(p.b(910, 160) > 50, "the 2D moved");
        CHECK((p.r(910, 160) > 100) == (own != 0), "the world's thing is in the wrong place");
    }

    // Bars at the sides of what is wider than 16:9: one frame, drawn in three shapes, and half way in.
    for (float in_by : {1.0f, 0.5f}) {
        begin(200, 0, 0);
        render_side_bars(16 / 9.0f, in_by);
        render_frame_end();
        for (int width : {960, 1280, 2560}) {
            settings(false, [&](RenderSettings &x) { x.aspect = width / 720.0f, x.width = width, x.height = 720; });
            p = read("flat_side_bars");
            const int bar = int((width > 1280 ? (width - 1280) / 2 : 0) * in_by);
            CHECK(p.r(bar + 2, 360) == 200 && p.r(width - bar - 3, 360) == 200, "bars too wide at %d", width);
            CHECK(!bar || (p.r(bar - 3, 0) == 0 && p.r(0, 719) == 0 && p.r(width - bar + 2, 360) == 0),
                  "bars too narrow at %d", width);
        }
    }

    // The frame read back into itself, twice: each capture is the frame at its own place in the order.
    for (int samples : {1, 4}) {
        settings(false, [&](RenderSettings &x) { x.samples = samples; });
        begin(40, 0, 0);
        sprite(style_of(RENDER_ADD), 0, 0, 320, 224, 0, 100, 0, 128);
        RenderTexture one = render_capture();
        sprite(style_of(RENDER_ADD), 0, 0, 640, 224, 0, 0, 80, 128);
        RenderTexture two = render_capture();
        sprite(style_of(RENDER_OPAQUE, one), 320, 0, 640, 112, 128, 128, 128, 128);
        sprite(style_of(RENDER_OPAQUE, two), 320, 112, 640, 224, 128, 128, 128, 128);
        render_frame_end();
        p = read("flat_capture");
        CHECK_RGB(p, 100, 100, 40, 100, 80, 0);
        CHECK_RGB(p, 340, 100, 40, 100, 0, 0);
        CHECK_RGB(p, 620, 100, 40, 0, 0, 0);
        CHECK_RGB(p, 340, 300, 40, 100, 80, 0);
        CHECK_RGB(p, 620, 300, 40, 0, 80, 0);
    }
}

// ---- frames: many of them, between them, and what stays from one to the next ----

void test_frames() {
    settings(false, [](RenderSettings &s) { s.width = 640, s.height = 224; });
    RenderCamera cam = game_camera();
    RenderMesh box = screen_quad(100, 100, 120, 120, 1000, RED), still = screen_quad(400, 100, 420, 120, 1000, GREEN);
    auto frame = [&](float x, bool cut) {
        begin();
        RenderCameraId c = render_add_camera(&cam, 1);
        float m[1][4][4];
        memcpy(m[0], IDENTITY, sizeof IDENTITY);
        m[0][3][0] = x * 1000 / 512;
        RenderInstance in = instance_of(box, c);
        in.bones = m;
        in.id.owner = 5;
        in.cut = cut;
        render_draw(&in);
        in = instance_of(still, c);
        in.id.owner = 6;
        render_draw(&in);
        render_frame_end();
    };
    frame(0, false);
    frame(40, false);
    Picture p = read("frames_half", 0.5f);
    CHECK(p.r(130, 110) == 200 && p.r(110, 110) == 0 && p.r(150, 110) == 0, "not half way");
    CHECK(p.g(410, 110) == 200, "what stands still moved");
    p = read("frames_quarter", 0.25f);
    CHECK(p.r(112, 110) == 200 && p.r(128, 110) == 200 && p.r(132, 110) == 0, "not a quarter of the way");
    p = read("frames_end", 1);
    CHECK(p.r(150, 110) == 200, "the frame itself is wrong");
    frame(0, true);
    p = read("frames_cut", 0.5f);
    CHECK(p.r(110, 110) == 200 && p.r(160, 110) == 0, "a cut was drawn as a movement");

    // Water: vertices of their own every frame, and a texture that runs round its edges.
    {
        settings(false, [](RenderSettings &s) { s.width = 640, s.height = 224; });
        RenderMesh low = screen_quad(100, 100, 120, 120, 1000, RED), high = screen_quad(140, 100, 160, 120, 1000, GREEN);
        RenderMesh meshes[2] = {low, high};
        for (RenderMesh m : meshes) {
            begin();
            RenderCameraId c = render_add_camera(&cam, 1);
            RenderInstance in = instance_of(m, c);
            in.id.owner = 5;
            render_draw(&in);
            render_frame_end();
        }
        p = read("frames_morph", 0.5f);
        CHECK_RGB(p, 130, 110, 100, 100, 0, 1);
        CHECK(p.at(110, 110) == 0xFF000000 && p.at(150, 110) == 0xFF000000, "the vertices are not half way");
        p = read("frames_morph_end", 1);
        CHECK_RGB(p, 150, 110, 0, 200, 0, 0);

        std::vector<uint32_t> px(64 * 32);
        for (size_t i = 0; i < px.size(); i++) // (a line across, two texels high)
            px[i] = i / 64 / 2 == 4 ? rgba(255, 255, 255, 128) : rgba(0, 0, 0, 128);
        render_texmem_upload(0x3A00, 1, 0, 0, 0, 64, 32, px.data());
        const uint64_t tex0 = 0x3A00ull | 1ull << 14 | 6ull << 26 | 5ull << 30 | 1ull << 34;
        const float white[4] = {128, 128, 128, 128};
        RenderMesh wall = screen_quad(100, 100, 164, 132, 1000, white);
        for (int i = 0; i < 2; i++) {
            begin();
            if (i) { // down by four
                std::vector<uint32_t> moved(px.size());
                for (size_t k = 0; k < px.size(); k++)
                    moved[(k + 4 * 64) % px.size()] = px[k];
                render_texmem_upload(0x3A00, 1, 0, 0, 0, 64, 32, moved.data());
                render_texmem_scrolled(0x3A00, 0, 4 / 32.0f);
            }
            RenderCameraId c = render_add_camera(&cam, 1);
            render_mesh_set_texture(wall, 0, render_texture_tex0(tex0));
            RenderInstance in = instance_of(wall, c);
            in.id.owner = 7;
            render_draw(&in);
            render_frame_end();
        }
        for (int k = 0; k <= 4; k++) {
            p = read("frames_scroll", float(k) / 4);
            bool right = true;
            for (int y = 0; y < 32; y++)
                right &= (p.r(130, 100 + y) > 128) == (y == 8 + k || y == 9 + k);
            CHECK(right, "the texture is not %d of 4 of the way down", k);
        }
        render_mesh_destroy(low);
        render_mesh_destroy(high);
        render_mesh_destroy(wall);
    }

    // The ring menu's way: a capture in one frame, its background for the frames after, at any size, even when the
    // frame with the capture was never shown.
    begin(0, 90, 0);
    render_capture();
    render_frame_end();
    for (int i = 0; i < 3; i++) {
        settings(false, [&](RenderSettings &s) { s.width = 640 + 64 * i, s.height = 224; });
        begin(200, 0, 0);
        sprite(style_of(RENDER_OPAQUE, render_last_capture()), 0, 0, 640, 224, 64, 64, 64, 128);
        render_frame_end();
        p = read("frames_menu");
        CHECK_RGB(p, 300, 100, 0, 45, 0, 1);
    }

    // Texture memory in use: one address, two pictures in one frame; and handles that come and go for long.
    settings(true);
    auto upload = [&](uint32_t colour) {
        std::vector<uint32_t> px(8 * 8, colour);
        render_texmem_upload(0x3B20, 1, 0, 0, 0, 8, 8, px.data());
        return render_texture_tex0(0x3B20ull | 1ull << 14 | 3ull << 26 | 3ull << 30 | 1ull << 34);
    };
    begin();
    sprite(style_of(RENDER_OPAQUE, upload(rgba(250, 0, 0, 128))), 0, 0, 100, 100, 128, 128, 128, 128);
    sprite(style_of(RENDER_OPAQUE, upload(rgba(0, 250, 0, 128))), 100, 0, 200, 100, 128, 128, 128, 128);
    render_frame_end();
    p = read("frames_one_address");
    CHECK_RGB(p, 50, 50, 250, 0, 0, 0);
    CHECK_RGB(p, 150, 50, 0, 250, 0, 0);
    int wrong = 0;
    for (uint32_t i = 0; i < 2500; i++) {
        uint32_t colour = rgba(i & 255, i >> 8, 77, 128);
        begin();
        sprite(style_of(RENDER_OPAQUE, upload(colour)), 0, 0, 100, 100, 128, 128, 128, 128);
        render_frame_end();
        if (i % 500 == 499) {
            p = read("frames_many");
            wrong += (p.at(50, 50) & 0xFFFFFF) != (colour & 0xFFFFFF);
        } else {
            render_present(1);
        }
    }
    CHECK(!wrong, "%d wrong after many textures", wrong);
    RenderStats st;
    render_stats(&st);
    CHECK(st.textures < 800, "%u textures kept", st.textures);

    // Every setting draws the same scene.
    for (int samples : {1, 2, 4, 8})
        for (int anisotropy : {1, 16}) {
            settings(false, [&](RenderSettings &s) {
                s.samples = samples, s.anisotropy = anisotropy, s.width = 1280, s.height = 960;
            });
            frame(0, true);
            p = read("frames_settings");
            CHECK(p.r(220, 470) == 200 && p.g(820, 470) == 200, "%d samples, anisotropy %d", samples, anisotropy);
        }
    render_mesh_destroy(box);
    render_mesh_destroy(still);
}

// ---- movie: pictures that change every frame ----

void test_movie() {
    std::vector<uint32_t> picture(64 * 32);
    auto show = [&](int n, bool drawn) {
        for (int y = 0; y < 32; y++)
            for (int x = 0; x < 64; x++)
                picture[size_t(y) * 64 + x] = rgba(uint32_t(n % 200), x < 32 ? 40 : 200, uint32_t(y * 8), 128);
        begin();
        RenderStyle2d s = style_of(RENDER_OPAQUE, render_texture_picture(picture.data(), 64, 32));
        s.nearest = false;
        s.clamp_texture = s.smooth = true;
        sprite(s, 0, 0, 640, 224, 128, 128, 128, 128);
        render_frame_end();
        return drawn ? read("movie") : Picture{};
    };
    RenderStats before, after;

    // At the picture's own size it is the picture, and between two frames it is the newer one.
    settings(false, [](RenderSettings &s) { s.width = 64, s.height = 32, s.aspect = 2; });
    Picture p = show(7, true);
    CHECK(p.w == 64 && p.h == 32, "the picture is %d x %d", p.w, p.h);
    settings(false, [](RenderSettings &s) { s.width = 640, s.height = 480; });
    p = show(9, true);
    CHECK_RGB(p, 100, 240, 9, 40, 124, 5);
    CHECK_RGB(p, 500, 240, 9, 200, 124, 5);
    // Sharper than bilinear at the step in the middle, with the overshoot of Catmull-Rom beside it.
    CHECK_RGB(p, 320, 240, 9, 120, 124, 14);
    CHECK(p.g(329, 240) > 200 && p.g(310, 240) < 40, "beside the step: %d %d", p.g(329, 240), p.g(310, 240));
    // Four corners: nothing comes in from the other side.
    CHECK(p.b(3, 2) < 8 && p.b(3, 477) > 240, "top %d, bottom %d", p.b(3, 2), p.b(3, 477));

    // Many of them, drawn or not, use a few images again.
    show(0, true);
    render_stats(&before);
    for (int i = 0; i < 700; i++) {
        p = show(i, i % 50 == 0 || i > 690);
        if (p.w)
            CHECK(near(p.r(320, 100), i % 200, 1.01), "picture %d: %d", i, p.r(320, 100));
    }
    render_stats(&after);
    CHECK(after.gpu_memory <= before.gpu_memory + 4 * 1024 * 1024, "%llu bytes on the GPU, then %llu",
          (unsigned long long)before.gpu_memory, (unsigned long long)after.gpu_memory);
    CHECK(after.gpu_pictures == before.gpu_pictures || (after.gpu_seconds > 0 && after.gpu_seconds < 10),
          "%g seconds on the GPU", after.gpu_seconds);
    // Another size, and frames without one until the images are given back
    picture.resize(64 * 64);
    for (int i = 0; i < 700; i++) {
        begin(1, 2, 3);
        if (i < 5) {
            RenderStyle2d s = style_of(RENDER_OPAQUE, render_texture_picture(picture.data(), 32, 64));
            sprite(s, 0, 0, 640, 224, 128, 128, 128, 128);
        }
        render_frame_end();
        if (i % 100 == 99)
            p = read("movie_after");
    }
    CHECK_RGB(p, 320, 200, 1, 2, 3, 0);
    p = show(77, true);
    CHECK_RGB(p, 100, 240, 77, 40, 124, 5);
}

// ---- speed: not a test; how long a heavy frame takes (er_render_test speed) ----

void time_speed() {
    settings(false, [](RenderSettings &s) { s.width = 1920, s.height = 1440, s.samples = 4, s.anisotropy = 16; });
    RenderCamera cam = game_camera();
    std::vector<RenderVertex> v;
    std::vector<uint32_t> index;
    std::vector<RenderMeshPart> parts;
    for (uint32_t k = 0; k < 10; k++) {
        parts.push_back({uint32_t(index.size()), 180, 0, false});
        for (uint32_t i = 0; i < 180; i++) {
            RenderVertex q{};
            q.position[0] = float((i * 37 + k * 11) % 100) / 5;
            q.position[1] = float((i * 53 + k * 7) % 100) / 5;
            q.position[2] = 1000 + float((i * 71) % 100);
            q.uv[2] = 1;
            memcpy(q.colour, GREY, sizeof GREY);
            index.push_back(uint32_t(v.size()));
            v.push_back(q);
        }
    }
    RenderMesh mesh =
        render_mesh_create(v.data(), uint32_t(v.size()), index.data(), uint32_t(index.size()), parts.data(), 10);
    const int frames = 300;
    double built = 0, drawn = 0;
    auto now = [] {
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
    };
    double start = now();
    for (int f = 0; f < frames; f++) {
        double a = now();
        begin();
        RenderCameraId c = render_add_camera(&cam, 1);
        for (int i = 0; i < 300; i++) {
            float m[1][4][4];
            memcpy(m[0], IDENTITY, sizeof IDENTITY);
            m[0][3][0] = float(i % 20 * 60 - 600 + f % 5);
            m[0][3][1] = float(i / 20 * 60 - 400);
            RenderInstance in = instance_of(mesh, c);
            in.bones = m;
            in.id.owner = uint64_t(i + 1);
            render_draw(&in);
        }
        render_frame_end();
        double b = now();
        render_present(0.5f);
        built += b - a;
        drawn += now() - b;
    }
    render_present(1);
    double all = now() - start;
    RenderStats s;
    render_stats(&s);
    // What putting it on a window of 2560x1440 costs, most of it reading that back: the differences count
    std::vector<uint32_t> pixels(2560 * 1440);
    for (int k = 0; k <= render::ScreenDrawer::SHARPEN; k++) {
        settings(false, [&](RenderSettings &x) {
            x.width = 1920, x.height = 1440, x.samples = 4;
            x.sharpening = k == render::ScreenDrawer::SHARPEN ? 1.0f : 0.0f;
            x.screen.shader = k == render::ScreenDrawer::SHARPEN ? PORT_SCREEN_OFF : k;
            x.screen.mask = PORT_CRT_MASK_SLOT;
            x.screen.retro = {1, 7, 2, 1, 0, 0, 1, 1, 1, 0.2f, 1, 0.1f, 1, 3, 1, 1, 1, 1, 1};
        });
        render_read_window(1, pixels.data(), 2560, 1440);
        double best = 1e9;
        for (int i = 0; i < 40; i++) {
            const double a = now();
            render_read_window(1, pixels.data(), 2560, 1440);
            best = std::min(best, now() - a);
        }
        printf("screen shader %d: %.2f ms\n", k, best);
    }
    printf("%u draws, %u triangles, 1920x1440, 4 samples: %.2f ms to build, %.2f to record (or wait), %.2f a picture\n",
           s.draw_calls, s.triangles, built / frames, drawn / frames, all / frames);
}

// ---- window: pictures handed to a window that is never shown ----

// The player menu's triangles over the picture as a window shows it
ui::Frame menu_frame(int w, int h) {
    ui::Frame f;
    f.width = w;
    f.height = h;
    f.vertices = {{0, 0, 60, 0, 0, 128, 0, 0}, {40, 0, 60, 0, 0, 128, 0, 0}, {0, 40, 60, 0, 0, 128, 0, 0},
                  {40, 40, 60, 0, 0, 128, 0, 0}, {0, 0, 255, 255, 255, 255, 0, 0}, {20, 0, 255, 255, 255, 255, 1, 0},
                  {0, 20, 255, 255, 255, 255, 0, 1}, {20, 20, 255, 255, 255, 255, 1, 1}};
    f.indices = {0, 1, 2, 2, 1, 3, 0, 1, 2, 2, 1, 3};
    f.draws.push_back({0, 6, 0, 0, 100, 100, false, {}});
    f.draws.push_back({6, 6, 4, 7, 300, 100, true, {300, 100, 10, 20}});
    return f;
}

void test_menu() {
    settings(false, [](RenderSettings &s) { s.width = 640, s.height = 480; });
    const int w = 900, h = 480;
    std::vector<uint32_t> pixels(size_t(w) * h);
    CHECK(!render_read_window(1, pixels.data(), w, h), "a window's picture before any frame");
    begin(100, 200, 40);
    render_frame_end();
    ui::Frame f = menu_frame(w, h);
    ui::TextureUpload up;
    up.id = 7;
    up.width = up.height = 1;
    up.rgba = {0, 0, 250, 255};
    f.uploads.push_back(up);
    render_ui(&f);
    CHECK(render_read_window(1, pixels.data(), w, h), "no window's picture");
    auto at = [&](int x, int y) { return pixels[size_t(y) * w + size_t(x)] & 0xFFFFFF; };
    CHECK(at(10, 240) == 0 && at(890, 240) == 0, "no black at the sides: %06X %06X", at(10, 240), at(890, 240));
    CHECK(at(450, 240) == 0x28C864, "the picture: %06X", at(450, 240));
    CHECK(at(105, 120) == 0x00003C, "the menu over the black: %06X", at(105, 120));
    CHECK(at(139, 139) == (0x14 << 16 | 0x64 << 8 | 0x6E) || at(139, 139) == (0x14 << 16 | 0x64 << 8 | 0x6D),
          "the menu's shade over the picture: %06X", at(139, 139));
    CHECK(at(305, 110) == 0xFA0000, "the texture: %06X", at(305, 110));
    CHECK(at(315, 110) == 0x28C864, "drawn outside its clip: %06X", at(315, 110));
    // The game's own picture never has it
    std::vector<uint32_t> own(640 * 480);
    CHECK(render_read_picture(1, own.data(), 640, 480) && (own[size_t(120) * 640 + 180] & 0xFFFFFF) == 0x28C864,
          "the menu is in the game's picture");
    // The texture stays without a new upload, goes when let go of, and nothing is left with no menu
    f.uploads.clear();
    f.releases = {7};
    render_ui(&f);
    CHECK(render_read_window(1, pixels.data(), w, h) && at(305, 110) == 0xFA0000, "the texture did not stay");
    f.releases.clear();
    render_ui(&f);
    CHECK(render_read_window(1, pixels.data(), w, h) && at(305, 110) == 0x28C864, "the texture is still there");
    render_ui(nullptr);
    CHECK(render_read_window(1, pixels.data(), w, h) && at(110, 110) == 0, "the menu is still there");

    // A picture eight times as large as the window: each of its pixels counts, so thin lines give one even grey
    settings(false, [](RenderSettings &x) { x.width = 2560, x.height = 1920; });
    begin();
    for (int i = 0; i < 640; i++) // (one column in four white)
        sprite(style_of(RENDER_OPAQUE), float(i), 0, float(i) + 0.25f, 224, 255, 255, 255, 128);
    render_frame_end();
    CHECK(render_read_window(1, pixels.data(), 320, 240), "no picture fitted to a small window");
    int uneven = 0;
    for (int i = 0; i < 320 * 240; i++)
        uneven += std::abs(int(pixels[size_t(i)] & 255) - 64) > 1;
    CHECK(!uneven, "%d pixels of a large picture fitted to a small window are not the middle of its own", uneven);
}

// A left half dark and a right half light, shown in a window with black at its sides
void test_screen() {
    using render::screen_grid;
    CHECK(screen_grid(4.0f / 3, 1343).beams == 224 && screen_grid(4.0f / 3, 1343).lines_a_beam == 2, "beams of two lines");
    CHECK(screen_grid(4.0f / 3, 1344).beams == 448 && screen_grid(4.0f / 3, 1344).columns == 640, "beams of one line");
    CHECK(screen_grid(16.0f / 9, 1080).columns == 853, "%.0f columns at 16:9", screen_grid(16.0f / 9, 1080).columns);

    const int w = 2000, h = 1344, left = 104, middle = 1000;
    std::vector<uint32_t> pixels(size_t(w) * h), plain;
    auto at = [&](int x, int y) { return pixels[size_t(y) * w + size_t(x)] & 0xFFFFFF; };
    auto green = [&](int x, int y) { return int(at(x, y) >> 8 & 255); };
    auto frame = [&] {
        begin(60, 60, 60);
        sprite(style_of(RENDER_OPAQUE), 320, 0, 640, 224, 180, 180, 180, 128);
        render_frame_end();
    };
    ui::Frame menu = menu_frame(w, h);
    menu.draws.pop_back();
    render_ui(&menu);
    PortScreenLook look{};
    look.mask = PORT_CRT_MASK_APERTURE;
    look.scanlines = 0.72f;
    look.brightness = 1;
    look.retro = {1, 5, PORT_RETRO_DITHER_BAYER4, 1, 0, 0, 1, 1, 1, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0};
    float sharpening = 0;
    int lines = 1344;
    bool strict = false;
    auto show = [&] {
        settings(strict, [&](RenderSettings &s) {
            s.height = strict ? 0 : lines, s.width = s.height * 4 / 3;
            s.screen = look;
            s.sharpening = sharpening;
        });
        frame();
        return render_read_window(1, pixels.data(), w, h);
    };
    CHECK(show() && at(middle - 300, 600) == 0x3C3C3C && at(middle + 300, 600) == 0xB4B4B4, "the plain picture");
    plain = pixels;

    // The GPU's time has the shader's in it, and only where there is one
    for (int with : {1, 0}) {
        look.shader = with ? PORT_SCREEN_CRT_HYLLIAN : PORT_SCREEN_OFF;
        for (int i = 0; i < 4; i++) // (each is asked about when its place is used again)
            show();
        RenderStats stats;
        render_stats(&stats);
        if (stats.gpu_pictures)
            CHECK((stats.gpu_shader_seconds > 0) == (with != 0) && stats.gpu_shader_seconds < stats.gpu_seconds,
                  "%g seconds of %g with%s a shader", stats.gpu_shader_seconds, stats.gpu_seconds, with ? "" : "out");
    }

    // Sharpening: nothing where the picture is even, more at an edge; the same picture's size or not
    for (int of : {1344, 896}) {
        lines = of;
        sharpening = 0;
        show();
        const int before = std::abs(green(middle, 600) - green(middle - 1, 600));
        sharpening = 1;
        CHECK(show() && at(middle - 300, 600) == 0x3C3C3C && at(middle + 300, 600) == 0xB4B4B4,
              "sharpening changed what is even: %06X %06X", at(middle - 300, 600), at(middle + 300, 600));
        const int after = std::abs(green(middle, 600) - green(middle - 1, 600));
        CHECK(after > before, "an edge of %d is one of %d sharpened, from %d lines", before, after, of);
        CHECK(at(left - 4, 600) == 0, "the side is not black");
    }
    lines = 1344;
    sharpening = 0;

    for (int s = PORT_SCREEN_SCANLINES; s < PORT_SCREEN_COUNT; s++) {
        look.shader = s;
        CHECK(show(), "no picture by screen shader %d", s);
        CHECK(at(left - 4, 600) == 0 && at(w - left + 4, 600) == 0, "shader %d draws at the sides", s);
        double dark = 0, light = 0;
        for (int y = 600; y < 660; y++)
            for (int x = 0; x < 60; x++)
                dark += green(middle - 360 + x, y), light += green(middle + 300 + x, y);
        dark /= 3600, light /= 3600;
        CHECK(dark > 20 && dark < 80 && light > 100 && light < 215, "shader %d: %.0f and %.0f of 60 and 180", s, dark, light);
        CHECK(at(102, 110) != 0 && at(102, 110) == (plain[size_t(110) * w + 102] & 0xFFFFFF),
              "the menu is not over shader %d", s);
        if (s != PORT_SCREEN_RETRO) // each of the game's lines three high, its middle the brightest
            CHECK(green(middle + 300, 601) > green(middle + 300, 600) && green(middle + 300, 601) > green(middle + 300, 602),
                  "shader %d has no lines: %d %d %d", s, green(middle + 300, 600), green(middle + 300, 601),
                  green(middle + 300, 602));
    }
    look.retro.bits = 1;
    look.retro.dither = PORT_RETRO_DITHER_NONE;
    CHECK(show() && at(middle - 300, 600) == 0 && at(middle + 300, 600) == 0xFFFFFF, "1 bit: %06X %06X",
          at(middle - 300, 600), at(middle + 300, 600));
    std::vector<uint32_t> own(1792 * 1344);
    CHECK(render_read_picture(1, own.data(), 1792, 1344) && (own[size_t(600) * 1792 + 1200] & 0xFFFFFF) == 0xB4B4B4,
          "the shader is in the game's own picture");
    strict = true;
    CHECK(show() && at(middle + 300, 600) == 0xB4B4B4, "a strict picture by a shader: %06X", at(middle + 300, 600));
    render_ui(nullptr);
}

void test_window() {
    ui::Frame menu = menu_frame(800, 450);
    menu.draws.pop_back();
    render_ui(&menu);
    // (the thread that has the window says how large it is, as port/game_render/native.c does each vblank)
    auto resize = [](int w, int h) {
#ifdef RENDER_SDL
        int windows = 0;
        SDL_Window **window = SDL_GetWindows(&windows);
        if (windows) {
            SDL_SetWindowSize(window[0], w, h);
            SDL_PumpEvents();
            SDL_GetWindowSizeInPixels(window[0], &w, &h);
        }
        SDL_free(window);
#endif
        render_window_size(w, h);
    };
    for (int i = 0; i < 12; i++) {
        settings(false, [&](RenderSettings &s) { s.vsync = i % 2 != 0; });
        begin(uint8_t(i * 20), 0, 0);
        sprite(style_of(RENDER_OPAQUE), 100, 50, 200, 100, 255, 255, 255, 128);
        render_frame_end();
        CHECK(render_present(1), "picture %d was not presented", i);
        if (i == 6)
            resize(400, 500);
        if (i == 8) {
            render_window_size(0, 0);
            CHECK(!render_present(1), "a minimised window was drawn on");
            resize(400, 500);
        }
    }
    Picture p = read("window");
    CHECK(p.w <= 400 && std::abs(p.w * 3 - p.h * 4) <= 4, "the picture is %d x %d", p.w, p.h);

    // A window that gets no pictures (the driver is not asked: gpu.cpp's faults)
    auto fault = [](const char *kind) {
#ifdef _WIN32
        _putenv_s("ER_RENDER_FAULT", kind);
#else
        setenv("ER_RENDER_FAULT", kind, 1);
#endif
    };
    CHECK(render_draws(), "the window's pictures cannot be made");
    fault("swapchain");
    resize(420, 500);
    RenderShow newest{};
    RenderShown r = RENDER_NOTHING_SHOWN;
    const auto from = std::chrono::steady_clock::now();
    auto since = [&] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count(); };
    begin(1, 2, 3);
    render_frame_end();
    while (r == RENDER_NOTHING_SHOWN && since() < 10) {
        r = render_show(&newest);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    CHECK(r == RENDER_LOST && since() > 4 && since() < 8, "%d after %.1f seconds without a swapchain", int(r), since());
    CHECK(!strcmp(render_lost_to(), "could not show its pictures in the window"), "%s", render_lost_to());
    CHECK(render_restart(nullptr), "it does not start again");
    CHECK(!render_draws(), "a window without a swapchain is taken to work");
    fault("");
    CHECK(render_restart(nullptr) && render_draws(), "it does not start again with a swapchain");
    resize(400, 500);
    begin(1, 2, 3);
    render_frame_end();
    CHECK(render_show(&newest) == RENDER_SHOWN, "nothing is shown after it");
}

} // namespace

double seconds() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// The pictures on a thread of their own while frames are built and everything a game does goes on.
void test_threads() {
    std::atomic<bool> stop{false};
    std::atomic<int> shown{0}, lost{0};
    std::thread pictures([&] {
        while (!stop) {
            RenderShow show{};
            show.when = seconds() + 0.002;
            show.has_hand = true;
            show.hand[0] = seconds();
            RenderShown r = render_show(&show);
            shown += r == RENDER_SHOWN;
            lost += r == RENDER_LOST;
            std::this_thread::yield();
        }
    });
    RenderCamera cam = game_camera();
    std::vector<RenderMesh> meshes;
    double end = seconds() + 3;
    int frames = 0, read_back = 0;
    for (; seconds() < end; frames++) {
        RenderFrameInfo info{};
        info.at = seconds();
        render_frame_begin(&info);
        const double hand[2] = {info.at, 0};
        render_frame_hand(hand, frames % 200 < 150);
        std::vector<uint32_t> px(16 * 16, rgba(uint32_t(frames) & 255, uint32_t(frames) >> 8, 9, 128));
        render_texmem_upload(0x3000, 1, 0, 0, 0, 16, 16, px.data());
        RenderTexture tex = render_texture_tex0(0x3000ull | 1ull << 14 | 4ull << 26 | 4ull << 30 | 1ull << 34);
        meshes.push_back(screen_quad(100, 100, 300, 200, 1000 + float(frames % 7), RED, tex));
        RenderCameraId c = render_add_camera(&cam, 1);
        for (RenderMesh m : meshes) {
            RenderInstance in = instance_of(m, c);
            in.id.owner = 5 + m;
            render_draw(&in);
        }
        if (frames % 50 == 0)
            render_capture();
        sprite(style_of(RENDER_OPAQUE, render_last_capture()), 0, 0, 100, 50, 64, 64, 64, 128);
        render_frame_end();
        if (meshes.size() > 20) {
            render_mesh_destroy(meshes.front());
            meshes.erase(meshes.begin());
        }
        if (frames % 97 == 0)
            settings(false, [&](RenderSettings &s) { s.width = 320 + frames % 300, s.height = 224; s.vsync = frames % 2; });
        if (frames % 211 == 0) {
            Picture p = read("threads");
            read_back++;
        }
        std::this_thread::sleep_for(std::chrono::microseconds(500));
    }
    stop = true;
    pictures.join();
    printf("%d frames, %d pictures, %d read back\n", frames, shown.load(), read_back);
    CHECK(shown > 50 && !lost, "%d pictures shown, lost %d times", shown.load(), lost.load());

    // The graphics device goes and comes back: what is in texture memory is still there.
    CHECK(render_restart(nullptr), "it does not start again");
    begin(0, 0, 50);
    std::vector<uint32_t> none;
    RenderTexture tex = render_texture_tex0(0x3000ull | 1ull << 14 | 4ull << 26 | 4ull << 30 | 1ull << 34);
    sprite(style_of(RENDER_OPAQUE, tex), 0, 0, 640, 224, 128, 128, 128, 128);
    render_frame_end();
    Picture p = read("restarted");
    frames--;
    CHECK(p.r(100, 100) == (frames & 255) && p.b(100, 100) == 9, "after a restart: %08x", p.at(100, 100));

    // The start's own trial, as strict, plain, wide and with many samples as play may ask for; nothing of it is seen after
    for (int samples : {1, 4, 8}) {
        settings(samples == 1, [&](RenderSettings &s) { s.samples = samples, s.aspect = samples == 8 ? 32.0f / 9 : 4.0f / 3; });
        CHECK(render_draws(), "its trial fails with %d samples", samples);
    }
    uint32_t one;
    CHECK(!render_read_picture(1, &one, 1, 1), "the trial's picture stays");
}

int main(int argc, char **argv) {
    std::map<std::string, void (*)()> groups = {
        {"memory", test_memory}, {"between", test_between}, {"view", test_view}, {"clock", test_clock}, {"meshes", test_meshes}, {"blends", test_blends},
        {"cut_outs", test_cut_outs}, {"flat", test_flat},     {"frames", test_frames},   {"layers", test_layers}, {"movie", test_movie},
        {"menu", test_menu}, {"screen", test_screen},     {"threads", test_threads},     {"window", test_window}, {"speed", time_speed}};
    std::string group = argc > 1 ? argv[1] : "";
    RenderConfig config{};
    for (int i = 2; i + 1 < argc; i++) {
        if (!strcmp(argv[i], "--dump"))
            dump_to = argv[i + 1];
        if (!strcmp(argv[i], "--gpu"))
            config.gpu = argv[i + 1];
    }
    if (!groups.count(group)) {
        printf(
            "usage: er_render_test memory|between|view|clock|threads|meshes|blends|cut_outs|flat|frames|layers|movie|menu|screen|window|speed [--dump DIR] [--gpu NAME]\n");
        return 2;
    }
    bool gpu = group != "memory" && group != "between" && group != "view" && group != "clock";
    config.validation = group != "speed";
    config.now = seconds;
    config.window_nowhere = group == "window"; // (when there is no SDL window)
#ifdef RENDER_SDL
    if (group == "window") {
        SDL_Window *w = nullptr;
        if (SDL_Init(SDL_INIT_VIDEO))
            w = SDL_CreateWindow("test", 800, 450, SDL_WINDOW_VULKAN | SDL_WINDOW_HIDDEN);
        config.sdl_window = w;
    }
#endif
    if (gpu && !render_init(&config)) {
        bool needed = getenv("ER_RENDER_NEEDS_GPU") != nullptr && group != "window";
        printf("%s: no Vulkan 1.3 here%s\n", needed ? "failed" : "skipped", group == "window" ? ", or no window" : "");
        return needed ? 1 : 77;
    }
    groups[group]();
    if (gpu) {
        RenderStats s;
        render_stats(&s);
        CHECK(!s.validation_messages, "%u validation messages", s.validation_messages);
        render_shutdown();
    }
#ifdef RENDER_SDL
    SDL_Quit();
#endif
    printf("%s: %d checks, %d failed\n", group.c_str(), checks, failures);
    return failures != 0;
}
