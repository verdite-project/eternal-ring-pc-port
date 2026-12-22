// render.h: builds frames and draws them. How and why: docs/render/DESIGN.md.
#include "render.h"

#include "frame_clock.h"
#include "gpu.h"
#include "layers.h"
#include "scene.h"
#include "texmem.h"
#include "screen.h"
#include "ui.h"
#include "window.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <optional>
#include <string>

#include "draw_frag.h"
#include "draw_frag_strict.h"
#include "flat_vert.h"
#include "mesh_vert.h"
#include "mesh_vert_strict.h"

namespace render {

// A buffer that goes when nothing holds it any more.
struct HeldBuffer {
    Gpu *gpu;
    Buffer buffer;
    ~HeldBuffer() { gpu->release(buffer); }
};

struct Mesh {
    std::shared_ptr<HeldBuffer> vertices, indices;
    // What is drawn at once: triangles of one part and one layer.
    struct Run {
        uint32_t first, count, part, layer;
    };
    std::vector<RenderMeshPart> parts; // (their textures: MeshEntry's, copied into each instance)
    std::vector<Run> runs;
    std::shared_ptr<const Solid> solid;
    uint32_t vertex_count = 0, index_count = 0;
    float most_alpha = 0;
    Hash128 shape{}; // of its triangles: two with the same shape differ in their vertices alone
};

namespace {

constexpr uint32_t TEXTURES = 4096, CAPTURES = 4;
constexpr uint32_t FIRST_CAPTURE = TEXTURES - CAPTURES - 1, LAST_CAPTURE = TEXTURES - 1;
constexpr uint64_t FORGET_AFTER = 600; // frames a texture stays without being drawn
constexpr uint64_t STILL_SHOWN = 10;   // frames after which one is no more in a picture (FrameClock keeps 8)
constexpr float LAYER_STEPS = 32, LAYER_SLOPE = 1 / 16.0f; // of depth: in steps of a float, and in pixels of its slope

// As shaders/scene.glsl has them.
struct GpuCamera {
    Matrix view;
    float focal[4], depth[4];
};
struct GpuInstance {
    float projection[4][4];
    float tint[4], point[4], point_colour[4], fog[4], fog_colour[4], eye[4];
    uint32_t camera, first_bone, lights, shade;
    uint32_t blend, holes, fogged;
    float fix;
};
struct GpuPoint {
    float place[2], pad[2], stq[3];
    uint32_t colour;
    float unused[4];
};
struct GpuScene {
    uint64_t cameras, bones, lights, instances, points, unused;
    float sample_shift[4], pixels[4];
};
struct GpuPush {
    uint64_t scene, vertices, before;
    uint32_t instance, texture, sampler, flags;
    float scroll[2], part;
};
static_assert(sizeof(GpuInstance) == 192 && sizeof(GpuPoint) == 48 && sizeof(GpuScene) == 80 && sizeof(GpuPush) == 56);

enum {
    FLAG_ONLY_HOLES = 1,
    FLAG_BLED_LAYER = 2,
    FLAG_NEAREST = 4,
    FLAG_CLAMP = 8,
    FLAG_DECAL = 16,
    FLAG_SMOOTH = 32,
    FLAG_HOLES_SHOW = 64,
    FLAG_ALPHA_PASS = 128, // times which: AlphaPass
    FLAG_SAMPLES = 512,    // times how many
    FLAG_MORPH = 8192,
};
enum GpuBlend { GPU_OPAQUE, GPU_ADD, GPU_SUBTRACT, GPU_TAKE_FRAME };
// "Over" with an alpha A that passes 1.0 takes A - 1 of the frame away from the source, whose colour may pass 1 as well,
// where a blend's numbers end. In three: the pixels up to 1.0; the others with their colour held to 1; what was past 1.
enum AlphaPass { ALPHA_ALL, ALPHA_UP_TO_ONE, ALPHA_ABOVE_ONE, ALPHA_THE_REST, ALPHA_PASSES };

struct Texture {
    Image image;
    Hash128 content;
    std::vector<Hash128> identities;
    bool holes = false, kept = false;
    float most_alpha = 0; // of what is not a hole
    uint32_t pins = 0;    // meshes that name it
    uint64_t used = 0;
    uint64_t scrolled = 0; // the frame its place in texture memory was moved in, and how far (render_texmem_scrolled)
    float scroll[2] = {};
};

struct MeshEntry {
    std::shared_ptr<const Mesh> mesh;
    std::vector<RenderTexture> textures;
};

struct TextureUpload {
    VkImage image;
    uint32_t width, height, layers, levels;
    std::vector<uint32_t> texels; // each layer's levels
};
struct BufferUpload {
    std::shared_ptr<HeldBuffer> to;
    std::vector<uint8_t> bytes;
};

uint32_t levels_of(uint32_t w, uint32_t h) {
    uint32_t n = 1;
    while (w > 1 || h > 1) {
        w = std::max(1u, w / 2);
        h = std::max(1u, h / 2);
        n++;
    }
    return n;
}

// A colour of a tag's own, the same in every run: a hue, bright or pale, from the letters.
void colour_of_tag(const char *tag, uint8_t out[3]) {
    uint32_t h = 2166136261u;
    for (const char *p = tag ? tag : "?"; *p; p++)
        h = (h ^ uint8_t(*p)) * 16777619u;
    h ^= h >> 15;
    float hue = float(h % 360) / 60, pale = float(h >> 12 & 3) * 0.15f;
    for (int i = 0; i < 3; i++) {
        float k = std::fmod(hue + float(i) * 2, 6.0f), v = std::clamp(std::fabs(k - 3) - 1, 0.0f, 1.0f);
        out[i] = uint8_t(255 * (pale + (1 - pale) * v));
    }
}
float packed_colour(const char *tag) {
    uint8_t c[3];
    colour_of_tag(tag ? tag : "(no tag)", c);
    return float(c[0] | c[1] << 8 | c[2] << 16);
}

// The holes' colour made from the texels around them, so that filtering does not draw a rim of what the PS2 hid.
std::vector<uint32_t> bleed(const std::vector<uint32_t> &in, int w, int h) {
    std::vector<uint32_t> out = in;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            if (in[size_t(y) * w + x] >> 24 != 255)
                continue;
            uint32_t sum[3] = {}, n = 0;
            for (int dy = -1; dy <= 1; dy++)
                for (int dx = -1; dx <= 1; dx++) {
                    uint32_t c = in[size_t((y + dy + h) % h) * w + (x + dx + w) % w];
                    if (c >> 24 == 255)
                        continue;
                    for (int k = 0; k < 3; k++)
                        sum[k] += (c >> (8 * k)) & 255;
                    n++;
                }
            if (n)
                out[size_t(y) * w + x] = 0xFF000000u | sum[0] / n | sum[1] / n << 8 | sum[2] / n << 16;
        }
    return out;
}

// Each texel from the four above it; holes give no colour, and two or more of them make a hole.
std::vector<uint32_t> half(const std::vector<uint32_t> &in, uint32_t w, uint32_t h) {
    uint32_t nw = std::max(1u, w / 2), nh = std::max(1u, h / 2);
    std::vector<uint32_t> out(size_t(nw) * nh);
    for (uint32_t y = 0; y < nh; y++)
        for (uint32_t x = 0; x < nw; x++) {
            uint32_t solid[4] = {}, all[4] = {}, n = 0;
            for (uint32_t k = 0; k < 4; k++) {
                uint32_t c = in[size_t(std::min(h - 1, y * 2 + k / 2)) * w + std::min(w - 1, x * 2 + k % 2)];
                bool hole = c >> 24 == 255;
                n += !hole;
                for (int b = 0; b < 4; b++) {
                    all[b] += (c >> (8 * b)) & 255;
                    solid[b] += hole ? 0 : (c >> (8 * b)) & 255;
                }
            }
            uint32_t c = 0;
            for (int b = 0; b < 4; b++)
                c |= (n ? (solid[b] + n / 2) / n : (all[b] + 2) / 4) << (8 * b);
            out[size_t(y) * nw + x] = n <= 2 ? c | 0xFF000000u : c;
        }
    return out;
}

class Renderer {
public:
    bool init(const RenderConfig &c);
    ~Renderer();

    void log(const std::string &s) {
        if (log_)
            log_(s.c_str());
        else
            fprintf(stderr, "%s\n", s.c_str());
    }

    // textures
    RenderTexture texture(const std::vector<uint32_t> &texels, uint32_t w, uint32_t h, bool keep);
    RenderTexture texture_tex0(uint64_t bits);
    RenderTexture texture_picture(const uint32_t *texels, uint32_t w, uint32_t h);
    RenderTexture add_texture(Texture &&t);
    void forget(RenderTexture t) {
        if (t < textures_.size())
            textures_[t].kept = false;
    }
    void touch(RenderTexture t) {
        if (t < textures_.size() && textures_[t].image.image)
            textures_[t].used = serial_;
    }
    bool drawable(RenderTexture t) const {
        return t >= FIRST_CAPTURE ? t < TEXTURES : t < known_.size() && known_[t].width;
    }
    float most_alpha(RenderTexture t, float vertex, bool cut) const;
    void forget_unused();
    bool all_pipelines();
    void forget_frames();

    // meshes
    RenderMesh make_mesh(const RenderVertex *v, uint32_t nv, const uint32_t *i, uint32_t ni, const RenderMeshPart *p,
                         uint32_t np);
    void update_mesh(RenderMesh m, const RenderVertex *v, uint32_t nv);
    void set_mesh_texture(RenderMesh m, uint32_t part, RenderTexture t);
    void destroy_mesh(RenderMesh m);

    // the frame being built
    bool building(const char *who) {
        if (!next_)
            log(std::string("render: ") + who + " outside a frame");
        return next_ != nullptr;
    }
    void begin_frame(const RenderFrameInfo &info) {
        next_ = std::make_shared<Frame>();
        next_->serial = ++serial_;
        next_->info = info;
        scrolled_.clear();
        set_fog(info.fog_colour[0], info.fog_colour[1], info.fog_colour[2]);
    }
    void use_game_fov() {
        if (next_)
            next_->info.game_fov = true;
    }
    void set_fog(uint8_t r, uint8_t g, uint8_t b) {
        fog_colour_[0] = r;
        fog_colour_[1] = g;
        fog_colour_[2] = b;
    }
    void draw(const RenderInstance &in);
    void flat(const RenderStyle2d &style, const RenderPoint2d *p, uint32_t n);
    void end();

    bool last_capture(uint32_t *pixels, uint32_t width, uint32_t height);

    // pictures
    void count() {
        stats.textures = uint32_t(by_content_.size());
        stats.meshes = uint32_t(meshes_.size() - 1 - free_meshes_.size());
        stats.validation_messages = gpu.validation_messages;
        stats.gpu_memory = gpu.allocated;
        stats.gpu_seconds = gpu.picture_seconds;
        stats.gpu_shader_seconds = gpu.shader_seconds;
        stats.gpu_pictures = gpu.pictures_timed;
    }
    void picture_size(const RenderSettings &with, int &w, int &h);
    static float shape_of(const RenderSettings &s) { return s.strict ? 1.0f : std::max(1.0f, s.aspect / (4.0f / 3.0f)); }
    static float fov_of(const RenderSettings &s) { return s.strict ? 1.0f : s.fov_scale; }
    float shape() const { return shape_of(asked_); }
    float fov() const { return fov_of(asked_); }
    void set_settings(const RenderSettings &s);
    const RenderSettings &asked() const { return asked_; }
    uint32_t tags(RenderTag *out, uint32_t room) const;
    // pixels null: to the window. `as_window`: what a window of that size shows, the menu in it
    RenderShown picture(const Shot &shot, uint32_t *pixels, int width, int height, bool as_window = false);
    // The newest frame, or on the way to it
    bool newest(float t, uint32_t *pixels, int width, int height, bool as_window = false);
    RenderShown show(const RenderShow &what);
    void record(VkCommandBuffer cmd, const Shot &shot);
    void scrolled(int block, float right, float down) {
        for (Scrolled &s : scrolled_)
            if (s.block == uint32_t(block)) {
                s.by[0] += right;
                s.by[1] += down;
                return;
            }
        scrolled_.push_back({uint32_t(block), {right, down}});
    }

    Gpu gpu;
    Window window;
    UiDrawer menu;
    ScreenDrawer screen;
    bool has_window = false;
    TextureMemory memory;
    std::shared_ptr<Frame> next_;
    Layers layers_; // the game's thread's
    RenderConfig config{};
    // Two threads: the game's builds frames and calls the rest; the pictures' calls show. `drawing` is held while a
    // picture is made and handed over, however long that takes; `state` only for a moment, never while waiting, and it is
    // the only one the game's thread takes while it plays. `drawing` first where both are.
    std::mutex drawing, state, menu_lock;
    // state:
    std::shared_ptr<const Frame> now_, before_, kept_;
    RenderStats stats{};
    RenderShowing showing{};
    FrameClock clock;

private:
    bool make_layouts();
    void make_samplers();
    VkPipeline pipeline(bool flat, GpuBlend blend);
    bool make_targets();
    bool make_targets(int width, int height, uint32_t samples);
    void drop_targets();
    void name_image(uint32_t index, VkImageView view);
    std::shared_ptr<HeldBuffer> make_held(const void *data, size_t size, VkBufferUsageFlags usage);
    void take_settings();
    void flush(VkCommandBuffer cmd);
    struct Part {
        float texels[4] = {};
        float start[2] = {0, 0}, times[2] = {1, 1};
    };
    Part part_shown(const Frame &frame, const SceneFlat &f) const;
    void begin_pass(VkCommandBuffer cmd, bool clear, const uint8_t colour[3]);
    void capture(VkCommandBuffer cmd, uint32_t index);
    void fit(VkCommandBuffer cmd, VkImage to, VkFormat format, uint32_t width, uint32_t height, VkImageLayout end,
             bool with_menu);
    bool by_shader(VkCommandBuffer cmd, VkImage to, VkFormat format, uint32_t width, uint32_t height, VkRect2D place,
                   float shape);
    void copy(VkCommandBuffer cmd, VkImage to, uint32_t width, uint32_t height, VkRect2D place);
    bool read_back(VkCommandBuffer cmd, VkImage from, uint32_t *pixels, uint32_t width, uint32_t height,
                   uint32_t alpha);
    void blit(VkCommandBuffer cmd, VkImage from, uint32_t fw, uint32_t fh, VkImage to, int x, int y, int w, int h);

    struct Scrolled {
        uint32_t block;
        float by[2];
    };
    // What pictures need to know of a texture
    struct Known {
        uint32_t width = 0, height = 0; // 0: it is not there
        bool holes = false;
    };

    void (*log_)(const char *) = nullptr;
    RenderSettings asked_{};   // the game's thread's; changed with `state`
    RenderSettings settings{}; // the pictures' (`drawing`)
    bool settings_changed_ = false;
    std::vector<Scrolled> scrolled_;
    std::vector<Known> known_; // (`drawing`) of each texture, as this picture began
    uint64_t serial_ = 0;
    uint8_t fog_colour_[3] = {};
    std::vector<Texture> textures_; // by handle; 0 is none
    std::vector<uint32_t> free_textures_;
    std::vector<uint32_t> movie_textures_; // texture_picture's
    std::unordered_map<Hash128, uint32_t, HashOfHash> by_content_, by_identity_;
    std::vector<MeshEntry> meshes_;
    std::vector<uint32_t> free_meshes_;
    std::vector<TextureUpload> texture_uploads_;
    std::vector<BufferUpload> buffer_uploads_;

    VkDescriptorSetLayout set_layout_ = VK_NULL_HANDLE;
    VkDescriptorPool set_pool_ = VK_NULL_HANDLE;
    VkDescriptorSet set_ = VK_NULL_HANDLE;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkSampler samplers_[6] = {};
    std::map<uint32_t, VkPipeline> pipelines_;

    Image colour_, depth_, picture_, captures_[CAPTURES + 1]; // the last: the newest capture of any frame
    Image halved_[4]; // the picture at a half, a quarter ...: made when it is shown that much smaller
    Image scaled_;    // as large as it is shown, to be sharpened from
    uint32_t wanted_samples_ = 0; // (samples_ is less when there is no memory for them)
    bool new_captures_ = false;
    uint64_t captured_ = 0; // the frame whose capture the last image has, drawn as it is; 0: none's
    VkSampleCountFlagBits samples_ = VK_SAMPLE_COUNT_1_BIT;
};

Renderer *self;

bool Renderer::init(const RenderConfig &c) {
    config = c;
    log_ = c.log;
    textures_.resize(1);
    meshes_.resize(1);
    GpuConfig g;
    g.validation = c.validation;
    g.gpu = c.gpu;
    g.log = [this](const std::string &s) { log(s); };
    if (c.sdl_window && !Window::prepare(c.sdl_window, g))
        return false;
    if (!c.sdl_window && c.window_nowhere)
        Window::prepare_nowhere(g);
    if (!gpu.init(g) || !make_layouts())
        return false;
    menu.attach(&gpu);
    screen.attach(&gpu);
    if (c.sdl_window || c.window_nowhere) {
        window.attach(&gpu, c.sdl_window);
        has_window = true;
    }
    RenderSettings s{};
    s.vsync = true;
    set_settings(s);
    take_settings();
    return true;
}

Renderer::~Renderer() {
    if (gpu.device) {
        gpu.wait_idle();
        next_ = nullptr;
        now_ = before_ = kept_ = nullptr;
        clock.clear();
        meshes_.clear();
        buffer_uploads_.clear();
        for (Texture &t : textures_)
            gpu.release(t.image);
        drop_targets();
        for (auto &p : pipelines_)
            vkDestroyPipeline(gpu.device, p.second, nullptr);
        for (VkSampler s : samplers_)
            vkDestroySampler(gpu.device, s, nullptr);
        vkDestroyPipelineLayout(gpu.device, layout_, nullptr);
        vkDestroyDescriptorPool(gpu.device, set_pool_, nullptr);
        vkDestroyDescriptorSetLayout(gpu.device, set_layout_, nullptr);
        menu.drop();
        screen.drop();
        window.detach();
    }
    gpu.shutdown();
}

bool Renderer::make_layouts() {
    VkDescriptorSetLayoutBinding b[2]{};
    b[0].binding = 0;
    b[0].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
    b[0].descriptorCount = 6;
    b[1].binding = 1;
    b[1].descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    b[1].descriptorCount = TEXTURES;
    b[0].stageFlags = b[1].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorBindingFlags flags[2] = {0, VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT |
                                                VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT};
    VkDescriptorSetLayoutBindingFlagsCreateInfo more{};
    more.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO;
    more.bindingCount = 2;
    more.pBindingFlags = flags;
    VkDescriptorSetLayoutCreateInfo set{};
    set.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    set.pNext = &more;
    set.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT;
    set.bindingCount = 2;
    set.pBindings = b;
    if (!gpu.ok(vkCreateDescriptorSetLayout(gpu.device, &set, nullptr, &set_layout_), "vkCreateDescriptorSetLayout"))
        return false;
    VkDescriptorPoolSize sizes[2] = {{VK_DESCRIPTOR_TYPE_SAMPLER, 6}, {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, TEXTURES}};
    VkDescriptorPoolCreateInfo pool{};
    pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT;
    pool.maxSets = 1;
    pool.poolSizeCount = 2;
    pool.pPoolSizes = sizes;
    if (!gpu.ok(vkCreateDescriptorPool(gpu.device, &pool, nullptr, &set_pool_), "vkCreateDescriptorPool"))
        return false;
    VkDescriptorSetAllocateInfo alloc{};
    alloc.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    alloc.descriptorPool = set_pool_;
    alloc.descriptorSetCount = 1;
    alloc.pSetLayouts = &set_layout_;
    if (!gpu.ok(vkAllocateDescriptorSets(gpu.device, &alloc, &set_), "vkAllocateDescriptorSets"))
        return false;
    VkPushConstantRange push{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(GpuPush)};
    VkPipelineLayoutCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    info.setLayoutCount = 1;
    info.pSetLayouts = &set_layout_;
    info.pushConstantRangeCount = 1;
    info.pPushConstantRanges = &push;
    return gpu.ok(vkCreatePipelineLayout(gpu.device, &info, nullptr, &layout_), "vkCreatePipelineLayout");
}

// Nearest, bilinear, and bilinear with mipmaps for the 3D; each repeating, then clamped.
void Renderer::make_samplers() {
    gpu.wait_idle();
    float most = gpu.features.samplerAnisotropy ? gpu.properties.limits.maxSamplerAnisotropy : 1.0f;
    float anisotropy = std::min(float(settings.anisotropy), most);
    VkDescriptorImageInfo images[6]{};
    for (int i = 0; i < 6; i++) {
        if (samplers_[i])
            vkDestroySampler(gpu.device, samplers_[i], nullptr);
        VkSamplerCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        info.magFilter = info.minFilter = i / 2 ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
        info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        info.addressModeU = info.addressModeV = info.addressModeW =
            i % 2 ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE : VK_SAMPLER_ADDRESS_MODE_REPEAT;
        if (i / 2 == 2 && settings.anisotropy > 1) {
            info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
            info.maxLod = VK_LOD_CLAMP_NONE;
            info.anisotropyEnable = anisotropy > 1;
            info.maxAnisotropy = anisotropy;
        }
        gpu.ok(vkCreateSampler(gpu.device, &info, nullptr, &samplers_[i]), "vkCreateSampler");
        images[i].sampler = samplers_[i];
    }
    VkWriteDescriptorSet w{};
    w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    w.dstSet = set_;
    w.descriptorCount = 6;
    w.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
    w.pImageInfo = images;
    vkUpdateDescriptorSets(gpu.device, 1, &w, 0, nullptr);
}

void Renderer::name_image(uint32_t index, VkImageView view) {
    VkDescriptorImageInfo image{};
    image.imageView = view;
    image.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    VkWriteDescriptorSet w{};
    w.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    w.dstSet = set_;
    w.dstBinding = 1;
    w.dstArrayElement = index;
    w.descriptorCount = 1;
    w.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    w.pImageInfo = &image;
    vkUpdateDescriptorSets(gpu.device, 1, &w, 0, nullptr);
}

VkPipeline Renderer::pipeline(bool flat, GpuBlend blend) {
    bool strict = settings.strict;
    uint32_t key = uint32_t(flat) | uint32_t(blend) << 1 | uint32_t(strict) << 3 | uint32_t(samples_) << 4;
    auto found = pipelines_.find(key);
    if (found != pipelines_.end())
        return found->second;

    auto module = [&](const uint32_t *code, size_t size) {
        VkShaderModuleCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        info.codeSize = size;
        info.pCode = code;
        VkShaderModule m = VK_NULL_HANDLE;
        gpu.ok(vkCreateShaderModule(gpu.device, &info, nullptr, &m), "vkCreateShaderModule");
        return m;
    };
    VkPipelineShaderStageCreateInfo stages[2]{};
    for (auto &s : stages) {
        s.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        s.pName = "main";
    }
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = flat     ? module(flat_vert, sizeof flat_vert)
                       : strict ? module(mesh_vert_strict, sizeof mesh_vert_strict)
                                : module(mesh_vert, sizeof mesh_vert);
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = strict ? module(draw_frag_strict, sizeof draw_frag_strict) : module(draw_frag, sizeof draw_frag);

    VkPipelineVertexInputStateCreateInfo vertex{};
    vertex.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    VkPipelineInputAssemblyStateCreateInfo assembly{};
    assembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo viewport{};
    viewport.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewport.viewportCount = viewport.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo raster{};
    raster.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    raster.lineWidth = 1;
    raster.depthBiasEnable = VK_TRUE;
    VkPipelineMultisampleStateCreateInfo multi{};
    multi.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multi.rasterizationSamples = samples_;
    VkPipelineDepthStencilStateCreateInfo depth{};
    depth.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    VkPipelineColorBlendAttachmentState at{};
    at.blendEnable = blend != GPU_OPAQUE;
    at.srcColorBlendFactor = VK_BLEND_FACTOR_ONE;
    at.dstColorBlendFactor = blend == GPU_SUBTRACT     ? VK_BLEND_FACTOR_ONE
                             : blend == GPU_TAKE_FRAME ? VK_BLEND_FACTOR_SRC_ALPHA
                                                       : VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    at.colorBlendOp = blend == GPU_SUBTRACT     ? VK_BLEND_OP_REVERSE_SUBTRACT
                      : blend == GPU_TAKE_FRAME ? VK_BLEND_OP_SUBTRACT
                                                : VK_BLEND_OP_ADD;
    at.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    // (the frame's alpha is never read)
    at.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT;
    VkPipelineColorBlendStateCreateInfo blending{};
    blending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    blending.attachmentCount = 1;
    blending.pAttachments = &at;
    VkDynamicState states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE,
                               VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE, VK_DYNAMIC_STATE_DEPTH_COMPARE_OP,
                               VK_DYNAMIC_STATE_DEPTH_BIAS};
    VkPipelineDynamicStateCreateInfo dynamic{};
    dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamic.dynamicStateCount = 6;
    dynamic.pDynamicStates = states;
    VkFormat colour = VK_FORMAT_R8G8B8A8_UNORM;
    VkPipelineRenderingCreateInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachmentFormats = &colour;
    rendering.depthAttachmentFormat = VK_FORMAT_D32_SFLOAT;
    VkGraphicsPipelineCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    info.pNext = &rendering;
    info.stageCount = 2;
    info.pStages = stages;
    info.pVertexInputState = &vertex;
    info.pInputAssemblyState = &assembly;
    info.pViewportState = &viewport;
    info.pRasterizationState = &raster;
    info.pMultisampleState = &multi;
    info.pDepthStencilState = &depth;
    info.pColorBlendState = &blending;
    info.pDynamicState = &dynamic;
    info.layout = layout_;
    VkPipeline p = VK_NULL_HANDLE;
    gpu.ok(vkCreateGraphicsPipelines(gpu.device, VK_NULL_HANDLE, 1, &info, nullptr, &p), "vkCreateGraphicsPipelines");
    for (auto &s : stages)
        vkDestroyShaderModule(gpu.device, s.module, nullptr);
    if (!p) { // (nothing may be drawn without it: the GPU itself would fault. All is made anew, or given up)
        gpu.lost = true;
        return VK_NULL_HANDLE;
    }
    return pipelines_[key] = p;
}

// ---- Textures ----

RenderTexture Renderer::texture(const std::vector<uint32_t> &texels, uint32_t w, uint32_t h, bool keep) {
    uint32_t shape[2] = {w, h};
    Hash128 content = hash_bytes(texels.data(), texels.size() * 4, hash_bytes(shape, sizeof shape));
    auto found = by_content_.find(content);
    if (found != by_content_.end()) {
        textures_[found->second].kept |= keep;
        textures_[found->second].used = serial_;
        return found->second;
    }
    if (free_textures_.empty() && textures_.size() >= FIRST_CAPTURE) {
        log("render: too many textures at once");
        return 0;
    }
    Texture t;
    t.content = content;
    t.kept = keep;
    t.used = serial_;
    for (uint32_t c : texels) {
        if (c >> 24 == 255)
            t.holes = true;
        else
            t.most_alpha = std::max(t.most_alpha, float(c >> 24));
    }
    uint32_t levels = levels_of(w, h), layers = t.holes ? 2 : 1;
    t.image = gpu.make_image(VK_FORMAT_R8G8B8A8_UNORM, w, h,
                             VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, layers, levels);
    if (!t.image.image)
        return 0;
    TextureUpload up{t.image.image, w, h, layers, levels, {}};
    for (uint32_t layer = 0; layer < layers; layer++) {
        std::vector<uint32_t> level = layer ? bleed(texels, int(w), int(h)) : texels;
        for (uint32_t l = 0, lw = w, lh = h; l < levels; l++) {
            if (l) {
                level = half(level, lw, lh);
                lw = std::max(1u, lw / 2);
                lh = std::max(1u, lh / 2);
            }
            up.texels.insert(up.texels.end(), level.begin(), level.end());
        }
    }
    texture_uploads_.push_back(std::move(up));
    return by_content_[content] = add_texture(std::move(t));
}

RenderTexture Renderer::add_texture(Texture &&t) {
    uint32_t handle;
    if (!free_textures_.empty()) {
        handle = free_textures_.back();
        free_textures_.pop_back();
        textures_[handle] = std::move(t);
    } else {
        handle = uint32_t(textures_.size());
        textures_.push_back(std::move(t));
    }
    name_image(handle, textures_[handle].image.view);
    return handle;
}

RenderTexture Renderer::texture_picture(const uint32_t *texels, uint32_t w, uint32_t h) {
    RenderTexture r = 0;
    // An image that no frame still to be shown has
    for (uint32_t i : movie_textures_) {
        const Texture &t = textures_[i];
        if (t.used + STILL_SHOWN <= serial_ && t.image.width == w && t.image.height == h)
            r = i;
    }
    if (!r) {
        if (free_textures_.empty() && textures_.size() >= FIRST_CAPTURE) {
            log("render: too many textures at once");
            return 0;
        }
        Texture t;
        t.most_alpha = 128;
        t.image = gpu.make_image(VK_FORMAT_R8G8B8A8_UNORM, w, h,
                                 VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, 1, 1);
        if (!t.image.image)
            return 0;
        r = add_texture(std::move(t));
        movie_textures_.push_back(r);
    }
    Texture &t = textures_[r];
    t.used = serial_;
    // (one that was never drawn, with no window to draw to, is still waiting)
    TextureUpload *up = nullptr;
    for (auto &u : texture_uploads_)
        if (u.image == t.image.image)
            up = &u;
    if (!up) {
        texture_uploads_.push_back({t.image.image, w, h, 1, 1, {}});
        up = &texture_uploads_.back();
    }
    up->texels.assign(texels, texels + size_t(w) * h);
    return r;
}

RenderTexture Renderer::texture_tex0(uint64_t bits) {
    TextureMemory::Tex0 t(bits);
    if (!TextureMemory::known(int(t.format)) ||
        (t.indexed() && t.clut_format != TextureMemory::CT32 && t.clut_format != TextureMemory::CT16 &&
         t.clut_format != TextureMemory::CT16S)) {
        log("render: a texture of a format not known: TEX0 format " + std::to_string(t.format));
        return 0;
    }
    Hash128 identity = memory.identity(t);
    auto found = by_identity_.find(identity);
    RenderTexture r = found != by_identity_.end() ? found->second : 0;
    if (!r) {
        r = texture(memory.decode(t), t.width, t.height, false);
        if (!r)
            return 0;
        by_identity_[identity] = r;
        textures_[r].identities.push_back(identity);
    }
    textures_[r].used = serial_;
    for (const Scrolled &s : scrolled_)
        if (s.block == t.block) {
            textures_[r].scrolled = serial_;
            memcpy(textures_[r].scroll, s.by, sizeof s.by);
        }
    return r;
}

void Renderer::forget_unused() {
    if (kept_) { // (its capture may have to be drawn again at another size)
        for (auto &i : kept_->instances)
            for (RenderTexture t : i.textures)
                touch(t);
        for (auto &f : kept_->flats)
            touch(f.style.texture);
    }
    for (uint32_t i = 1; i < textures_.size(); i++) {
        Texture &t = textures_[i];
        if (!t.image.image || t.kept || t.pins || t.used + FORGET_AFTER > serial_)
            continue;
        auto movie = std::find(movie_textures_.begin(), movie_textures_.end(), i);
        if (movie != movie_textures_.end())
            movie_textures_.erase(movie);
        else
            by_content_.erase(t.content);
        for (auto &h : t.identities)
            by_identity_.erase(h);
        for (size_t k = 0; k < texture_uploads_.size(); k++)
            if (texture_uploads_[k].image == t.image.image)
                texture_uploads_.erase(texture_uploads_.begin() + k--);
        gpu.release(t.image);
        t = {};
        // The handle comes back only when no submission can still be reading it.
        gpu.later([this, i] {
            std::lock_guard<std::mutex> hold(state);
            free_textures_.push_back(i);
        });
    }
}

// ---- Meshes ----

std::shared_ptr<HeldBuffer> Renderer::make_held(const void *data, size_t size, VkBufferUsageFlags usage) {
    auto h = std::make_shared<HeldBuffer>();
    h->gpu = &gpu;
    h->buffer = gpu.make_buffer(size, usage | VK_BUFFER_USAGE_TRANSFER_DST_BIT, false);
    const uint8_t *p = static_cast<const uint8_t *>(data);
    if (h->buffer.buffer)
        buffer_uploads_.push_back({h, std::vector<uint8_t>(p, p + size)});
    return h;
}

static_assert(sizeof(RenderVertex) == 14 * 4, "mesh.vert reads 14 words a vertex");

static float most_alpha_of(const RenderVertex *v, uint32_t n) {
    float a = 0;
    for (uint32_t i = 0; i < n; i++)
        a = std::max(a, v[i].colour[3]);
    return a;
}

RenderMesh Renderer::make_mesh(const RenderVertex *v, uint32_t nv, const uint32_t *i, uint32_t ni,
                               const RenderMeshPart *p, uint32_t np) {
    if (!nv || !ni || !np)
        return 0;
    for (uint32_t k = 0; k < ni; k++)
        if (i[k] >= nv) {
            log("render: a mesh with an index past its vertices");
            return 0;
        }
    for (uint32_t k = 0; k < np; k++)
        if (uint64_t(p[k].first_index) + p[k].index_count > ni || p[k].index_count % 3) {
            log("render: a mesh with a part past its triangles");
            return 0;
        }
    auto m = std::make_shared<Mesh>();
    m->vertices =
        make_held(v, nv * sizeof *v, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT);
    std::shared_ptr<Solid> solid = make_solid(v, nv, i, ni);
    std::vector<uint8_t> layer = layers_within(*solid);
    std::vector<uint32_t> sorted; // each part's triangles by layer
    sorted.reserve(ni);
    for (uint8_t l : layer)
        solid->deepest = std::max(solid->deepest, l);
    for (uint32_t k = 0; k < np; k++)
        for (uint32_t l = 0; l <= solid->deepest; l++) {
            Mesh::Run run{uint32_t(sorted.size()), 0, k, l};
            for (uint32_t t = p[k].first_index; t < p[k].first_index + p[k].index_count; t += 3)
                if (layer[t / 3] == l)
                    sorted.insert(sorted.end(), {i[t], i[t + 1], i[t + 2]});
            run.count = uint32_t(sorted.size()) - run.first;
            if (run.count)
                m->runs.push_back(run);
        }
    m->solid = std::move(solid);
    m->indices = make_held(sorted.data(), sorted.size() * sizeof *i, VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
    if (!m->vertices->buffer.buffer || !m->indices->buffer.buffer)
        return 0;
    m->parts.assign(p, p + np);
    m->vertex_count = nv;
    m->index_count = ni;
    m->most_alpha = most_alpha_of(v, nv);
    m->shape = hash_bytes(i, ni * sizeof *i, hash_bytes(&nv, sizeof nv));
    MeshEntry e;
    e.mesh = std::move(m);
    for (uint32_t k = 0; k < np; k++) {
        e.textures.push_back(p[k].texture);
        if (p[k].texture && p[k].texture < textures_.size())
            textures_[p[k].texture].pins++;
    }
    uint32_t handle;
    if (!free_meshes_.empty()) {
        handle = free_meshes_.back();
        free_meshes_.pop_back();
        meshes_[handle] = std::move(e);
    } else {
        handle = uint32_t(meshes_.size());
        meshes_.push_back(std::move(e));
    }
    return handle;
}

void Renderer::update_mesh(RenderMesh h, const RenderVertex *v, uint32_t nv) {
    if (h >= meshes_.size() || !meshes_[h].mesh || meshes_[h].mesh->vertex_count != nv) {
        log("render: an update that does not fit its mesh");
        return;
    }
    auto m = std::make_shared<Mesh>(*meshes_[h].mesh);
    m->vertices =
        make_held(v, nv * sizeof *v, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT);
    m->most_alpha = most_alpha_of(v, nv);
    m->solid = make_solid(v, nv, m->solid->indices.data(), uint32_t(m->solid->indices.size()));
    if (m->vertices->buffer.buffer)
        meshes_[h].mesh = std::move(m);
}

void Renderer::set_mesh_texture(RenderMesh h, uint32_t part, RenderTexture t) {
    if (h >= meshes_.size() || !meshes_[h].mesh || part >= meshes_[h].textures.size())
        return;
    RenderTexture &old = meshes_[h].textures[part];
    if (t && t < textures_.size())
        textures_[t].pins++;
    if (old && old < textures_.size()) {
        textures_[old].pins--;
        textures_[old].used = serial_;
    }
    old = t;
}

void Renderer::destroy_mesh(RenderMesh h) {
    if (!h || h >= meshes_.size() || !meshes_[h].mesh)
        return;
    for (uint32_t k = 0; k < meshes_[h].textures.size(); k++)
        set_mesh_texture(h, k, 0);
    meshes_[h] = {};
    free_meshes_.push_back(h);
}

// ---- A frame ----

// The most alpha a pixel can come out with. A hole's 255 counts where the test lets it through: with no test, or when
// the vertex's alpha has taken it below 255.
float Renderer::most_alpha(RenderTexture t, float vertex, bool cut) const {
    if (!t || t >= textures_.size())
        return vertex;
    float most = textures_[t].most_alpha * vertex / 128, hole = std::min(255.0f, 255 * vertex / 128);
    return textures_[t].holes && (!cut || hole < 254.5f) ? std::max(most, hole) : most;
}

void Renderer::draw(const RenderInstance &in) {
    if (in.mesh >= meshes_.size() || !meshes_[in.mesh].mesh)
        return;
    if (in.camera >= next_->cameras.size() || !in.bones || !in.bone_count || in.bone_count > RENDER_MAX_BONES) {
        log(std::string("render: a draw without its camera or bones: ") + (in.tag ? in.tag : "?"));
        return;
    }
    const MeshEntry &e = meshes_[in.mesh];
    SceneInstance s;
    s.in = in;
    s.mesh = e.mesh;
    s.solid = e.mesh->solid;
    s.textures = in.texture ? std::vector<RenderTexture>(e.textures.size(), in.texture) : e.textures;
    s.first_bone = uint32_t(next_->bones.size());
    s.lights = 0;
    memcpy(s.fog_colour, fog_colour_, 3);
    next_->bones.resize(s.first_bone + in.bone_count);
    memcpy(&next_->bones[s.first_bone], in.bones, in.bone_count * sizeof(Matrix));
    for (uint32_t i = 0; i < in.bone_count; i++) {
        float &there = next_->bones[s.first_bone + i].m[3][3]; // 0 marks a hidden bone (the game's is a zero matrix)
        if (in.hidden_bones && in.hidden_bones[i])
            there = 0;
        else if (there != 0)
            there = 1;
    }
    if (in.shade == RENDER_SHADE_LIT || in.shade == RENDER_SHADE_ENVIRONMENT) {
        if (!in.lights) {
            log(std::string("render: a lit draw without lights: ") + (in.tag ? in.tag : "?"));
            return;
        }
        SceneLights l;
        memcpy(&l.direction, in.lights->direction, sizeof l.direction);
        memcpy(&l.colour, in.lights->colour, sizeof l.colour);
        // (a model's draws in a row share their lights)
        if (next_->lights.empty() || memcmp(&next_->lights.back(), &l, sizeof l))
            next_->lights.push_back(l);
        s.lights = uint32_t(next_->lights.size() - 1);
    }
    if (in.state.blend == RENDER_OVER) {
        float vertex = in.shade == RENDER_SHADE_LIT           ? 128 * in.tint[3]
                       : in.shade == RENDER_SHADE_ENVIRONMENT ? 127.5f * in.tint[3]
                       : in.shade == RENDER_SHADE_VERTEX      ? e.mesh->most_alpha * in.tint[3]
                                                              : in.tint[3];
        for (RenderTexture t : s.textures)
            s.above_one |= most_alpha(t, vertex, in.state.holes == RENDER_HOLES_CUT) > 128.5f;
    }
    for (RenderTexture t : s.textures)
        touch(t);
    if (!scrolled_.empty() && !in.texture)
        for (size_t p = 0; p < s.textures.size(); p++) {
            RenderTexture t = s.textures[p];
            if (t && t < textures_.size() && textures_[t].scrolled == serial_) {
                s.scrolls.resize(s.textures.size() * 2);
                memcpy(&s.scrolls[p * 2], textures_[t].scroll, sizeof textures_[t].scroll);
            }
        }
    next_->items.push_back({SceneItem::INSTANCE, uint32_t(next_->instances.size())});
    next_->instances.push_back(std::move(s));
}

void Renderer::flat(const RenderStyle2d &style, const RenderPoint2d *p, uint32_t n) {
    if (!n)
        return;
    float left = p[0].x, right = p[0].x, most = 0;
    SceneFlat f{style, uint32_t(next_->points.size()), n, style.anchor == RENDER_ANCHOR_STRETCH};
    for (uint32_t i = 0; i < n; i++) {
        left = std::min(left, p[i].x);
        right = std::max(right, p[i].x);
        most = std::max(most, float(p[i].colour[3]));
        next_->points.push_back(
            {p[i].x, p[i].y, p[i].s, p[i].t, p[i].q, {p[i].colour[0], p[i].colour[1], p[i].colour[2], p[i].colour[3]}});
    }
    // Fades and tints cover any shape; a full-screen picture of the game's keeps its own.
    if (left <= 0 && right >= RENDER_SCREEN_W && (!style.texture || style.texture >= FIRST_CAPTURE))
        f.stretch = true;
    f.above_one = style.blend == RENDER_OVER && most_alpha(style.texture, most, style.cut_holes) > 128.5f;
    touch(style.texture);
    next_->items.push_back({SceneItem::FLAT, uint32_t(next_->flats.size())});
    next_->flats.push_back(f);
}

void Renderer::end() {
    // (only this thread changes now_: it may be read without the lock)
    next_->links = link_frames(now_.get(), *next_);
    layers_.give(*next_);
    double done = config.now ? config.now() : 0;
    std::lock_guard<std::mutex> hold(state);
    before_ = now_;
    now_ = std::move(next_);
    next_ = nullptr;
    if (now_->captures)
        kept_ = now_;
    clock.add({now_, kept_, now_->info.at, done});
    if (serial_ % 64 == 0)
        forget_unused();
}

uint32_t Renderer::tags(RenderTag *out, uint32_t room) const {
    std::vector<RenderTag> all;
    auto add = [&](const char *tag) {
        if (!tag)
            tag = "(no tag)";
        for (RenderTag &t : all)
            if (!strcmp(t.tag, tag)) {
                t.draws++;
                return;
            }
        RenderTag t{tag, {}, 1};
        colour_of_tag(tag, t.colour);
        all.push_back(t);
    };
    for (size_t i = 0; now_ && i < now_->items.size(); i++) {
        const SceneItem &item = now_->items[i];
        if (item.kind == SceneItem::INSTANCE)
            add(now_->instances[item.index].in.tag);
        else if (item.kind == SceneItem::FLAT)
            add(now_->flats[item.index].style.tag);
    }
    for (uint32_t i = 0; i < room && i < all.size(); i++)
        out[i] = all[i];
    return uint32_t(all.size());
}

// ---- Pictures ----

void Renderer::set_settings(const RenderSettings &in) {
    RenderSettings s = in;
    if (s.aspect <= 0)
        s.aspect = 4.0f / 3;
    if (s.fov_scale <= 0)
        s.fov_scale = 1;
    s.anisotropy = std::clamp(s.anisotropy, 1, 16);
    s.samples = s.samples >= 8 ? 8 : s.samples >= 4 ? 4 : s.samples >= 2 ? 2 : 1;
    std::lock_guard<std::mutex> hold(state);
    asked_ = s;
    settings_changed_ = true;
}

// Before a picture: what was asked for since the last.
void Renderer::take_settings() {
    RenderSettings s;
    {
        std::lock_guard<std::mutex> hold(state);
        if (!settings_changed_)
            return;
        settings_changed_ = false;
        s = asked_;
    }
    bool samplers = !samplers_[0] || s.anisotropy != settings.anisotropy;
    settings = s;
    if (samplers)
        make_samplers();
    if (has_window)
        window.set_vsync(s.vsync, s.adaptive_sync);
}

void Renderer::picture_size(const RenderSettings &with, int &w, int &h) {
    if (with.strict) {
        w = RENDER_SCREEN_W;
        h = RENDER_SCREEN_H;
        return;
    }
    w = with.width;
    h = with.height;
    if (w > 0 && h > 0)
        return;
    int ww = 0, wh = 0;
    if (has_window)
        window.size(ww, wh);
    if (ww > 0 && wh > 0) { // as large as fits, in its shape
        float shape = std::max(with.aspect, 4.0f / 3);
        w = std::max(1, std::min(ww, int(std::lround(float(wh) * shape))));
        h = std::max(1, std::min(wh, int(std::lround(float(ww) / shape))));
    } else {
        w = int(std::lround(640 * shape_of(with)));
        h = 448;
    }
}

void Renderer::drop_targets() {
    gpu.release(colour_);
    gpu.release(depth_);
    gpu.release(picture_);
    for (Image &i : captures_)
        gpu.release(i);
    gpu.release(scaled_);
    for (Image &i : halved_)
        gpu.release(i);
}

bool Renderer::make_targets() {
    int w, h;
    picture_size(settings, w, h);
    int most = int(gpu.properties.limits.maxImageDimension2D);
    w = std::min(w, most);
    h = std::min(h, most);
    VkSampleCountFlags can =
        gpu.properties.limits.framebufferColorSampleCounts & gpu.properties.limits.framebufferDepthSampleCounts;
    uint32_t samples = settings.strict ? 1 : uint32_t(settings.samples);
    while (samples > 1 && !(can & samples))
        samples /= 2;
    if (picture_.image && picture_.width == uint32_t(w) && picture_.height == uint32_t(h) && wanted_samples_ == samples)
        return true;
    wanted_samples_ = samples;
    while (!make_targets(w, h, samples)) {
        if (samples == 1)
            return false;
        samples /= 2;
        log("render: no memory for a picture of " + std::to_string(w) + "x" + std::to_string(h) + " with " +
            std::to_string(samples * 2) + " samples: " + std::to_string(samples));
    }
    return true;
}

bool Renderer::make_targets(int w, int h, uint32_t samples) {
    // The captures' places in the descriptor set are written again below: nothing may be reading them.
    gpu.wait_idle();
    drop_targets();
    samples_ = VkSampleCountFlagBits(samples);
    const VkFormat rgba = VK_FORMAT_R8G8B8A8_UNORM;
    picture_ = gpu.make_image(rgba, w, h, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                                             VK_IMAGE_USAGE_SAMPLED_BIT);
    depth_ = gpu.make_image(VK_FORMAT_D32_SFLOAT, w, h, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, 1, 1, samples_);
    if (samples > 1)
        colour_ = gpu.make_image(rgba, w, h, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, 1, 1, samples_);
    bool good = picture_.image && depth_.image && (samples == 1 || colour_.image);
    for (uint32_t i = 0; i <= CAPTURES; i++) {
        captures_[i] = gpu.make_image(rgba, w, h, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                                                      VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
        good = good && captures_[i].image;
        if (good)
            name_image(FIRST_CAPTURE + i, captures_[i].view);
    }
    new_captures_ = true;
    captured_ = 0;
    if (!good)
        drop_targets();
    return good;
}

// What was made since the last submission, copied to the GPU before anything reads it.
void Renderer::flush(VkCommandBuffer cmd) {
    constexpr VkPipelineStageFlags2 COPY = VK_PIPELINE_STAGE_2_COPY_BIT, CLEAR = VK_PIPELINE_STAGE_2_CLEAR_BIT,
                                    READ = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    constexpr VkAccessFlags2 WRITE = VK_ACCESS_2_TRANSFER_WRITE_BIT, SAMPLE = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
    std::vector<BufferUpload> buffers;
    std::vector<TextureUpload> textures;
    {
        // (what is freed from here on waits for this submission, so what is named here stays)
        std::lock_guard<std::mutex> hold(state);
        buffers.swap(buffer_uploads_);
        textures.swap(texture_uploads_);
        known_.resize(textures_.size());
        for (size_t i = 0; i < textures_.size(); i++)
            known_[i] = textures_[i].image.image
                            ? Known{textures_[i].image.width, textures_[i].image.height, textures_[i].holes}
                            : Known{};
    }
    for (auto &u : buffers) {
        Span s = gpu.span(u.bytes.size());
        if (!s.buffer)
            return; // (lost: nothing of this is submitted)
        memcpy(s.data, u.bytes.data(), u.bytes.size());
        VkBufferCopy c{s.offset, 0, u.bytes.size()};
        vkCmdCopyBuffer(cmd, s.buffer, u.to->buffer.buffer, 1, &c);
    }
    if (!buffers.empty()) {
        VkMemoryBarrier2 b{};
        b.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
        b.srcStageMask = COPY;
        b.srcAccessMask = WRITE;
        b.dstStageMask = VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_INDEX_INPUT_BIT;
        b.dstAccessMask = VK_ACCESS_2_SHADER_STORAGE_READ_BIT | VK_ACCESS_2_INDEX_READ_BIT;
        VkDependencyInfo d{};
        d.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        d.memoryBarrierCount = 1;
        d.pMemoryBarriers = &b;
        vkCmdPipelineBarrier2(cmd, &d);
    }
    for (auto &u : textures) {
        // (READ: an image used again waits for the draws of the frame it was in)
        gpu.barrier(u.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, READ, 0, COPY, WRITE);
        Span s = gpu.span(u.texels.size() * 4);
        if (!s.buffer)
            return;
        memcpy(s.data, u.texels.data(), u.texels.size() * 4);
        std::vector<VkBufferImageCopy> copies;
        VkDeviceSize at = s.offset;
        for (uint32_t layer = 0; layer < u.layers; layer++)
            for (uint32_t l = 0; l < u.levels; l++) {
                VkBufferImageCopy c{};
                c.bufferOffset = at;
                c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, l, layer, 1};
                c.imageExtent = {std::max(1u, u.width >> l), std::max(1u, u.height >> l), 1};
                at += VkDeviceSize(c.imageExtent.width) * c.imageExtent.height * 4;
                copies.push_back(c);
            }
        vkCmdCopyBufferToImage(cmd, s.buffer, u.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, uint32_t(copies.size()),
                               copies.data());
        gpu.barrier(u.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, COPY,
                    WRITE, READ, SAMPLE);
    }
    if (new_captures_) {
        for (Image &i : captures_) {
            gpu.barrier(i.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                        VK_PIPELINE_STAGE_2_NONE, 0, CLEAR, WRITE);
            VkClearColorValue black{};
            black.float32[3] = 128 / 255.0f;
            VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
            vkCmdClearColorImage(cmd, i.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &all);
            gpu.barrier(i.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, CLEAR,
                        WRITE, READ, SAMPLE);
        }
        new_captures_ = false;
    }
}

void Renderer::begin_pass(VkCommandBuffer cmd, bool clear, const uint8_t colour[3]) {
    VkRenderingAttachmentInfo c{};
    c.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    c.imageView = colour_.image ? colour_.view : picture_.view;
    c.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    if (colour_.image) {
        c.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
        c.resolveImageView = picture_.view;
        c.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    }
    c.loadOp = clear ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
    c.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    for (int i = 0; i < 3; i++)
        c.clearValue.color.float32[i] = colour[i] / 255.0f;
    c.clearValue.color.float32[3] = 128 / 255.0f; // (what a capture is read back with: 1.0)
    VkRenderingAttachmentInfo z{};
    z.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    z.imageView = depth_.view;
    z.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
    z.loadOp = c.loadOp;
    z.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo info{};
    info.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    info.renderArea.extent = {picture_.width, picture_.height};
    info.layerCount = 1;
    info.colorAttachmentCount = 1;
    info.pColorAttachments = &c;
    info.pDepthAttachment = &z;
    vkCmdBeginRendering(cmd, &info);
}

void Renderer::blit(VkCommandBuffer cmd, VkImage from, uint32_t fw, uint32_t fh, VkImage to, int x, int y, int w,
                    int h) {
    VkImageBlit b{};
    b.srcSubresource = b.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
    b.srcOffsets[1] = {int(fw), int(fh), 1};
    b.dstOffsets[0] = {x, y, 0};
    b.dstOffsets[1] = {x + w, y + h, 1};
    vkCmdBlitImage(cmd, from, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, to, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &b,
                   int(fw) == w && int(fh) == h ? VK_FILTER_NEAREST : VK_FILTER_LINEAR);
}

constexpr VkPipelineStageFlags2 DRAWN = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
constexpr VkAccessFlags2 DRAWN_WRITE = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
                         DRAWN_ANY = DRAWN_WRITE | VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT;
constexpr VkPipelineStageFlags2 ZTEST =
    VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
constexpr VkAccessFlags2 ZWRITE = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                         ZANY = ZWRITE | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
constexpr VkPipelineStageFlags2 TRANSFER = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;

void Renderer::capture(VkCommandBuffer cmd, uint32_t index) {
    gpu.barrier(picture_.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, DRAWN,
                DRAWN_WRITE, TRANSFER, VK_ACCESS_2_TRANSFER_READ_BIT);
    for (uint32_t i : {index, CAPTURES}) {
        VkImage to = captures_[i].image;
        gpu.barrier(to, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0, TRANSFER, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        blit(cmd, picture_.image, picture_.width, picture_.height, to, 0, 0, int(picture_.width), int(picture_.height));
        gpu.barrier(to, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, TRANSFER,
                    VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                    VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    }
    gpu.barrier(picture_.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                TRANSFER, 0, DRAWN, DRAWN_ANY);
    // The pass that goes on reads what the one before wrote.
    if (colour_.image)
        gpu.barrier(colour_.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    DRAWN, DRAWN_WRITE, DRAWN, DRAWN_ANY);
    gpu.barrier(depth_.image, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, ZTEST,
                ZWRITE, ZTEST, ZANY, VK_IMAGE_ASPECT_DEPTH_BIT);
}

// The part of its texture that a 2D draw shows, in whole texels. The game's numbers are often a little inside it (0.13 to
// 127.87, 0.51 to 64), so that the PS2's rounding never leaves it; where each texel is a pixel of 640x448, they are put
// on its edges (s and t become start + times * s), and every texel is as large as the next.
Renderer::Part Renderer::part_shown(const Frame &frame, const SceneFlat &f) const {
    Part part;
    const RenderTexture t = f.style.texture;
    if (!t || !drawable(t))
        return part;
    const float size[2] = {float(t >= FIRST_CAPTURE ? picture_.width : known_[t].width),
                           float(t >= FIRST_CAPTURE ? picture_.height : known_[t].height)},
                pixels[2] = {1, 2};
    for (int axis = 0; axis < 2; axis++) {
        float least = 1e9f, most = -1e9f, from = 1e9f, to = -1e9f;
        for (uint32_t k = f.first_point; k < f.first_point + f.count; k++) {
            const ScenePoint &p = frame.points[k];
            const float at = (axis ? p.t : p.s) / p.q * size[axis], place = axis ? p.y : p.x;
            least = std::min(least, at);
            most = std::max(most, at);
            from = std::min(from, place);
            to = std::max(to, place);
        }
        const float first = std::floor(least + 0.02f), last = std::max(first + 1, std::ceil(most - 0.02f));
        // (only texels whose middle it reaches: the title's 0.51 keeps the rubbish in its first line out)
        part.texels[axis] = std::max(first, std::ceil(least - 0.5f));
        part.texels[axis + 2] = std::max(part.texels[axis] + 1, std::min(last, std::floor(most + 0.5f)));
        if (f.count == 6 && most > least && std::fabs((to - from) * pixels[axis] - (last - first)) < 0.01f) {
            part.times[axis] = (last - first) / (most - least);
            part.start[axis] = (first - least * part.times[axis]) / size[axis];
        }
    }
    return part;
}

// Leaves the picture ready to be copied from.
void Renderer::record(VkCommandBuffer cmd, const Shot &shot) {
    const Frame &now = *shot.now;
    const float t = shot.t;
    const Frame *before = t < 1 ? shot.before.get() : nullptr;
    Moved moved = move_between(before, now, now.links, t, shot.turn);
    RenderStats stats{};
    stats.instances = uint32_t(now.instances.size());
    stats.quads = uint32_t(now.flats.size());
    stats.passes = 1 + now.captures;
    stats.paired = moved.paired;
    stats.cut = moved.cut;
    stats.unpaired = moved.unpaired;

    const float wide = shape_of(settings), view = now.info.game_fov ? 1.0f : fov_of(settings);
    // how far from the middle what is anchored to a side has its edge
    const float side = settings.side_area > 0 ? std::clamp(settings.side_area / (4.0f / 3) / wide, 1 / wide, 1.0f) : 1;
    GpuScene scene{};
    scene.pixels[0] = RENDER_SCREEN_W / 2 * wide * view;
    scene.pixels[1] = RENDER_SCREEN_H / 2 * view;
    if (settings.strict) { // the GS samples a pixel at its corner; the field's half line moves the picture up
        scene.sample_shift[0] = 0.5f / scene.pixels[0];
        scene.sample_shift[1] = (now.info.half_line ? 0.0f : 0.5f) / scene.pixels[1];
    }
    auto array = [&](size_t count, size_t size) { return gpu.span(std::max<size_t>(1, count) * size); };

    Span cameras = array(now.cameras.size(), sizeof(GpuCamera));
    for (size_t i = 0; i < now.cameras.size(); i++) {
        const RenderCamera &c = moved.cameras[i];
        float hx = RENDER_SCREEN_W / 2 * wide * (c.fixed_shape ? 1 : view);
        float hy = RENDER_SCREEN_H / 2 * (c.fixed_shape ? 1 : view);
        GpuCamera g{};
        memcpy(&g.view, c.view, sizeof g.view);
        g.focal[0] = c.focal[0] / hx;
        g.focal[1] = c.focal[1] / hy;
        g.focal[2] = (c.centre[0] - RENDER_SCREEN_W / 2) / hx;
        g.focal[3] = (c.centre[1] - RENDER_SCREEN_H / 2) / hy;
        g.depth[0] = c.z_scale;
        g.depth[1] = c.z_offset;
        memcpy(cameras.data + i * sizeof g, &g, sizeof g);
    }
    Span bones = array(moved.bones.size(), sizeof(Matrix));
    if (!moved.bones.empty())
        memcpy(bones.data, moved.bones.data(), moved.bones.size() * sizeof(Matrix));
    Span lights = array(now.lights.size(), sizeof(SceneLights));
    if (!now.lights.empty())
        memcpy(lights.data, now.lights.data(), now.lights.size() * sizeof(SceneLights));

    // The instances, then one for each run of 2D.
    Span instances = array(now.instances.size() + now.flats.size(), sizeof(GpuInstance));
    for (size_t i = 0; i < now.instances.size(); i++) {
        const RenderInstance &in = moved.instances[i];
        const SceneInstance &s = now.instances[i];
        GpuInstance g{};
        memcpy(g.projection, in.projection, sizeof g.projection);
        memcpy(g.tint, in.tint, sizeof g.tint);
        memcpy(g.point, in.point_light, sizeof g.point);
        memcpy(g.point_colour, in.point_colour, sizeof in.point_colour);
        g.point_colour[3] = (in.flat_texture && (settings.strict || settings.bent_textures) ? 1 : 0) +
                            (in.whole_triangles ? 2 : 0) + (in.early_near ? 4 : 0);
        memcpy(g.fog, in.fog, sizeof in.fog);
        g.fog[2] = in.z_bias;
        g.fog[3] = in.z_offset_bias;
        for (int k = 0; k < 3; k++) {
            g.fog_colour[k] = s.fog_colour[k];
            g.eye[k] = in.environment_eye[k];
        }
        g.eye[3] = settings.tags ? packed_colour(in.tag) : 0;
        g.camera = in.camera;
        g.first_bone = s.first_bone;
        g.lights = s.lights;
        g.shade = in.shade;
        g.blend = in.state.blend;
        g.holes = in.state.holes;
        g.fogged = !in.state.fog ? 0 : in.fog_from_vertex ? 2 : 1;
        g.fix = in.state.fix;
        memcpy(instances.data + i * sizeof g, &g, sizeof g);
    }
    Span points = array(now.points.size(), sizeof(GpuPoint));
    for (size_t i = 0; i < now.flats.size(); i++) {
        const SceneFlat &f = now.flats[i];
        GpuInstance g{};
        g.blend = f.style.blend;
        g.holes = f.style.cut_holes ? RENDER_HOLES_CUT : RENDER_HOLES_DRAWN;
        g.fix = f.style.fix;
        g.eye[3] = settings.tags ? packed_colour(f.style.tag) : 0;
        float across = f.stretch ? 1 : wide;
        float nearer = f.style.anchor == RENDER_ANCHOR_WORLD && !f.stretch ? 1 / view : 1;
        float edge = f.stretch                               ? 0
                     : f.style.anchor == RENDER_ANCHOR_LEFT  ? 1 / wide - side
                     : f.style.anchor == RENDER_ANCHOR_RIGHT ? side - 1 / wide
                                                             : 0;
        Part part = f.style.smooth && !settings.strict ? part_shown(now, f) : Part{};
        memcpy(g.point, part.texels, sizeof g.point);
        memcpy(instances.data + (now.instances.size() + i) * sizeof g, &g, sizeof g);
        for (uint32_t k = f.first_point; k < f.first_point + f.count; k++) {
            const ScenePoint &p = now.points[k];
            GpuPoint q{};
            q.place[0] = (p.x / (RENDER_SCREEN_W / 2) - 1) * nearer / across + edge + scene.sample_shift[0];
            if (f.style.anchor == RENDER_ANCHOR_SIDES) // which edge, and how far in from it; q: the shape left between, over 4:3
                q.place[0] = p.x * (1 - p.s * std::max(0.0f, 1 - p.q / wide));
            q.place[1] = (p.y / (RENDER_SCREEN_H / 2) - 1) * nearer + scene.sample_shift[1];
            q.stq[0] = part.start[0] + part.times[0] * p.s;
            q.stq[1] = part.start[1] + part.times[1] * p.t;
            q.stq[2] = p.q;
            memcpy(&q.colour, p.colour, 4);
            memcpy(points.data + k * sizeof q, &q, sizeof q);
        }
    }
    scene.cameras = cameras.address;
    scene.bones = bones.address;
    scene.lights = lights.address;
    scene.instances = instances.address;
    scene.points = points.address;
    Span whole = gpu.span(sizeof scene);
    memcpy(whole.data, &scene, sizeof scene);

    gpu.barrier(picture_.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, DRAWN | TRANSFER,
                0, DRAWN, DRAWN_ANY);
    if (colour_.image)
        gpu.barrier(colour_.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, DRAWN,
                    DRAWN_WRITE, DRAWN, DRAWN_ANY);
    gpu.barrier(depth_.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, ZTEST, ZWRITE, ZTEST,
                ZANY, VK_IMAGE_ASPECT_DEPTH_BIT);

    auto set_up = [&] {
        VkViewport v{0, 0, float(picture_.width), float(picture_.height), 0, 1};
        VkRect2D all{{0, 0}, {picture_.width, picture_.height}};
        vkCmdSetViewport(cmd, 0, 1, &v);
        vkCmdSetScissor(cmd, 0, 1, &all);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 1, &set_, 0, nullptr);
    };
    // A layer lies this much further off than the one before it: for places that come out a hair apart, and for corners
    // that the rasterizer moves to its grid (1/256 of a pixel), which tells most where a surface is seen from the side.
    uint32_t moved_back = ~0u;
    auto move_back = [&](uint32_t layers) {
        if (layers != moved_back)
            vkCmdSetDepthBias(cmd, -float(layers) * LAYER_STEPS, 0, -float(layers) * LAYER_SLOPE);
        moved_back = layers;
    };
    move_back(0);
    VkPipeline bound = VK_NULL_HANDLE;
    auto use = [&](bool is_flat, RenderBlend blend, int alpha_pass, VkCompareOp test, bool z_test, bool z_write) {
        if (settings.tags && blend != RENDER_OPAQUE)
            blend = RENDER_OVER;
        GpuBlend b = blend == RENDER_OPAQUE           ? GPU_OPAQUE
                     : blend == RENDER_SUBTRACT       ? GPU_SUBTRACT
                     : alpha_pass == ALPHA_ABOVE_ONE ? GPU_TAKE_FRAME
                                                      : GPU_ADD;
        VkPipeline p = pipeline(is_flat, b);
        if (!p)
            return false;
        if (p != bound)
            vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
        bound = p;
        vkCmdSetDepthTestEnable(cmd, z_test);
        vkCmdSetDepthWriteEnable(cmd, z_write);
        vkCmdSetDepthCompareOp(cmd, test);
        return true;
    };
    auto name_texture = [&](GpuPush &push, RenderTexture tex, bool nearest, bool clamp, bool in_3d, bool cut) {
        push.texture = tex && drawable(tex) ? tex : ~0u;
        push.sampler = (nearest ? 0 : in_3d ? 4 : 2) + (clamp ? 1 : 0);
        push.flags = (nearest ? FLAG_NEAREST : 0) | (clamp ? FLAG_CLAMP : 0);
        // (where holes are drawn, it is with their own colour)
        if (cut && !settings.strict && !nearest && tex < known_.size() && known_[tex].holes)
            push.flags |= FLAG_BLED_LAYER | (samples_ > 1 ? FLAG_SAMPLES * uint32_t(samples_) : 0);
    };
    auto send = [&](const GpuPush &push) {
        vkCmdPushConstants(cmd, layout_, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof push,
                           &push);
    };

    begin_pass(cmd, true, now.info.clear);
    set_up();
    uint32_t captured = 0;
    for (const SceneItem &item : now.items) {
        if (item.kind == SceneItem::CAPTURE) {
            vkCmdEndRendering(cmd);
            capture(cmd, captured++ % CAPTURES);
            begin_pass(cmd, false, now.info.clear);
            continue;
        }
        GpuPush push{};
        push.scene = whole.address;
        if (item.kind == SceneItem::FLAT) {
            const SceneFlat &f = now.flats[item.index];
            push.instance = uint32_t(now.instances.size()) + item.index;
            name_texture(push, f.style.texture, f.style.nearest,
                         f.style.clamp_texture || f.style.texture >= FIRST_CAPTURE, false, f.style.cut_holes);
            if (f.style.smooth && drawable(f.style.texture))
                push.flags |= FLAG_SMOOTH | (f.style.cut_holes ? 0 : FLAG_HOLES_SHOW);
            const uint32_t flags = push.flags;
            const bool passes = f.above_one && !settings.tags;
            for (int pass = passes ? ALPHA_UP_TO_ONE : ALPHA_ALL; pass < (passes ? ALPHA_PASSES : 1); pass++) {
                if (!use(true, f.style.blend, pass, VK_COMPARE_OP_ALWAYS, false, false))
                    continue;
                push.flags = flags | FLAG_ALPHA_PASS * uint32_t(pass);
                send(push);
                vkCmdDraw(cmd, f.count, 1, f.first_point, 0);
                stats.draw_calls++;
                stats.triangles += f.count / 3;
            }
            continue;
        }
        const SceneInstance &s = now.instances[item.index];
        const RenderState &state = s.in.state;
        VkCompareOp test = state.depth == RENDER_DEPTH_GREATER  ? VK_COMPARE_OP_GREATER
                           : state.depth == RENDER_DEPTH_GEQUAL ? VK_COMPARE_OP_GREATER_OR_EQUAL
                                                                : VK_COMPARE_OP_ALWAYS;
        push.vertices = s.mesh->vertices->buffer.address;
        const Link link = before ? now.links.instances[item.index] : Link{};
        const bool moves = link.before >= 0 && !link.cut;
        if (moves) {
            const Mesh &was = *before->instances[size_t(link.before)].mesh;
            if (&was != s.mesh.get() && was.shape == s.mesh->shape) {
                push.before = was.vertices->buffer.address;
                push.part = t;
                push.flags = FLAG_MORPH;
            }
        }
        const uint32_t morph = push.flags;
        push.instance = item.index;
        vkCmdBindIndexBuffer(cmd, s.mesh->indices->buffer.buffer, 0, VK_INDEX_TYPE_UINT32);
        const bool passes = s.above_one && !settings.tags;
        const int most_again = state.holes == RENDER_HOLES_KEEP_DEPTH ? 2 : 1;
        for (int again = 0; again < most_again; again++) {
            for (int pass = passes ? ALPHA_UP_TO_ONE : ALPHA_ALL; pass < (passes ? ALPHA_PASSES : 1); pass++) {
                // (the rest is added to pixels that the pass before has given their depth)
                bool rest = pass == ALPHA_THE_REST;
                if (!use(false, state.blend, pass,
                         rest && test == VK_COMPARE_OP_GREATER ? VK_COMPARE_OP_GREATER_OR_EQUAL : test, true,
                         state.depth_write && !again && !rest))
                    continue;
                for (const Mesh::Run &run : s.mesh->runs) {
                    const RenderMeshPart &part = s.mesh->parts[run.part];
                    move_back(settings.strict || state.depth != RENDER_DEPTH_GREATER ? 0 : s.layer + run.layer);
                    name_texture(push, s.textures[run.part], part.nearest, s.in.clamp_texture, true,
                                 state.holes == RENDER_HOLES_CUT);
                    push.flags |= morph | (again ? FLAG_ONLY_HOLES : 0) | (part.decal ? FLAG_DECAL : 0) |
                                  FLAG_ALPHA_PASS * uint32_t(pass);
                    for (int k = 0; k < 2; k++) // (what was new this step was already there before it moved)
                        push.scroll[k] =
                            before && !s.scrolls.empty() ? s.scrolls[run.part * 2 + size_t(k)] * (1 - t) : 0;
                    send(push);
                    vkCmdDrawIndexed(cmd, run.count, 1, run.first, 0, 0);
                    stats.draw_calls++;
                    stats.triangles += run.count / 3;
                }
            }
        }
    }
    vkCmdEndRendering(cmd);
    gpu.barrier(picture_.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, DRAWN,
                DRAWN_WRITE, TRANSFER, VK_ACCESS_2_TRANSFER_READ_BIT);
    if (now.captures)
        captured_ = t >= 1 && !shot.turn.any() ? now.serial : 0;
    stats.validation_messages = gpu.validation_messages;
    stats.gpu_memory = gpu.allocated;
    std::lock_guard<std::mutex> hold(state);
    for (size_t i = 0; i < now.cameras.size(); i++)
        if (now.cameras[i].id == RENDER_WORLD_CAMERA) {
            const auto &v = moved.cameras[i].view;
            for (int k = 0; k < 3; k++) {
                showing.eye[k] = -(v[k][0] * v[3][0] + v[k][1] * v[3][1] + v[k][2] * v[3][2]);
                showing.ahead[k] = v[k][2];
            }
            break;
        }
    this->stats = stats;
}

// The picture on another image, as large as fits in it, black around it, and the menu over both.
void Renderer::fit(VkCommandBuffer cmd, VkImage to, VkFormat format, uint32_t width, uint32_t height,
                   VkImageLayout end, bool with_menu) {
    float shape = settings.strict ? 4.0f / 3 : std::max(settings.aspect, 4.0f / 3);
    int w = std::min(int(width), int(std::lround(float(height) * shape)));
    int h = std::min(int(height), int(std::lround(float(width) / shape)));
    const VkRect2D place{{(int(width) - w) / 2, (int(height) - h) / 2}, {uint32_t(w), uint32_t(h)}};
    VkImageLayout now = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    VkPipelineStageFlags2 stage = DRAWN;
    VkAccessFlags2 access = DRAWN_WRITE;
    if (!by_shader(cmd, to, format, width, height, place, shape)) {
        copy(cmd, to, width, height, place);
        now = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        stage = TRANSFER;
        access = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    }
    if (with_menu && menu.showing()) {
        gpu.barrier(to, now, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, stage, access, DRAWN, DRAWN_ANY);
        menu.draw(cmd, to, format, width, height);
        now = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
        stage = DRAWN;
        access = DRAWN_WRITE;
    }
    bool shown = end == VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    gpu.barrier(to, now, end, stage, access, shown ? VK_PIPELINE_STAGE_2_NONE : TRANSFER,
                shown ? 0 : VK_ACCESS_2_TRANSFER_READ_BIT);
}

// By a screen shader, or sharpened. False: neither is asked for, or it cannot be, and nothing was drawn.
bool Renderer::by_shader(VkCommandBuffer cmd, VkImage to, VkFormat format, uint32_t width, uint32_t height,
                         VkRect2D place, float shape) {
    const bool looks = settings.screen.shader != PORT_SCREEN_OFF;
    const int shader = looks ? settings.screen.shader : ScreenDrawer::SHARPEN;
    if (settings.strict || (!looks && settings.sharpening <= 0) || !screen.ready(shader, format))
        return false;
    const Image *from = &picture_;
    // A screen shader scales by itself; sharpening is of the picture as large as it is shown.
    const uint32_t w = place.extent.width, h = place.extent.height;
    if (!looks && (picture_.width != w || picture_.height != h)) {
        if (scaled_.width != w || scaled_.height != h) {
            gpu.release(scaled_);
            scaled_ = gpu.make_image(picture_.format, w, h, VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
        }
        if (!scaled_.image)
            return false;
    }
    gpu.barrier(to, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, TRANSFER, 0, DRAWN, DRAWN_ANY);
    gpu.screen_shader(false);
    if (!looks && (picture_.width != w || picture_.height != h)) {
        copy(cmd, scaled_.image, w, h, {{0, 0}, {w, h}});
        from = &scaled_;
    }
    constexpr VkPipelineStageFlags2 READ = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    gpu.barrier(from->image, from == &picture_ ? VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL : VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, from == &picture_ ? DRAWN | TRANSFER : TRANSFER,
                from == &picture_ ? DRAWN_WRITE : VK_ACCESS_2_TRANSFER_WRITE_BIT, READ, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    const bool drawn = screen.draw(cmd, shader, settings.screen, settings.sharpening, *from, shape,
                                   config.now ? config.now() : 0, to, format, width, height, place);
    gpu.screen_shader(true);
    if (from == &picture_)
        gpu.barrier(picture_.image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, READ,
                    0, TRANSFER, VK_ACCESS_2_TRANSFER_READ_BIT);
    return drawn;
}

// As it is, only scaled.
void Renderer::copy(VkCommandBuffer cmd, VkImage to, uint32_t width, uint32_t height, VkRect2D place) {
    const int w = int(place.extent.width), h = int(place.extent.height);
    gpu.barrier(to, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, TRANSFER, 0, TRANSFER,
                VK_ACCESS_2_TRANSFER_WRITE_BIT);
    if (w != int(width) || h != int(height)) {
        VkClearColorValue black{};
        VkImageSubresourceRange all{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdClearColorImage(cmd, to, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &all);
        gpu.barrier(to, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, TRANSFER,
                    VK_ACCESS_2_TRANSFER_WRITE_BIT, TRANSFER, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    }
    // One reading of four texels does for up to half the size; a picture made larger still is halved first, all of it counted.
    const Image *from = &picture_;
    for (Image &half : halved_) {
        if (from->width <= uint32_t(w) * 2 && from->height <= uint32_t(h) * 2)
            break;
        if (!half.image)
            half = gpu.make_image(picture_.format, (from->width + 1) / 2, (from->height + 1) / 2,
                                  VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                                      VK_IMAGE_USAGE_SAMPLED_BIT); // (every image has a view, which needs a use)
        if (!half.image)
            break;
        gpu.barrier(half.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, TRANSFER, 0, TRANSFER,
                    VK_ACCESS_2_TRANSFER_WRITE_BIT);
        blit(cmd, from->image, from->width, from->height, half.image, 0, 0, int(half.width), int(half.height));
        gpu.barrier(half.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, TRANSFER,
                    VK_ACCESS_2_TRANSFER_WRITE_BIT, TRANSFER, VK_ACCESS_2_TRANSFER_READ_BIT);
        from = &half;
    }
    blit(cmd, from->image, from->width, from->height, to, place.offset.x, place.offset.y, w, h);
}

RenderShown Renderer::picture(const Shot &shot, uint32_t *pixels, int width, int height, bool as_window) {
    if (gpu.lost)
        return RENDER_LOST;
    take_settings();
    if (!shot.now || !make_targets())
        return gpu.lost ? RENDER_LOST : RENDER_NOTHING_SHOWN;
    // A capture an earlier frame made is drawn if it never was, or was at another size or on the way to its frame.
    if (shot.kept && shot.kept != shot.now && captured_ != shot.kept->serial) {
        VkCommandBuffer cmd = gpu.begin();
        flush(cmd);
        Shot kept;
        kept.now = shot.kept;
        record(cmd, kept);
        gpu.submit();
    }
    VkSemaphore ready = VK_NULL_HANDLE, drawn = VK_NULL_HANDLE;
    VkImage to = VK_NULL_HANDLE;
    VkCommandBuffer cmd = gpu.begin();
    const bool to_window = !pixels && has_window;
    if (to_window)
        to = window.acquire(ready, drawn);
    flush(cmd);
    if (to_window && !to) { // (minimised, or the screen does not take pictures now)
        gpu.submit();
        return gpu.lost ? RENDER_LOST : RENDER_NOTHING_SHOWN;
    }
    const double began = config.now ? config.now() : 0;
    record(cmd, shot);
    gpu.picture_drawn();

    if (to) {
        std::lock_guard<std::mutex> hold(menu_lock);
        fit(cmd, to, window.format, window.width, window.height, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, window.attachable);
    }
    if (!pixels) {
        gpu.submit(ready, drawn);
        {
            std::lock_guard<std::mutex> hold(state);
            showing.cpu_seconds = config.now ? config.now() - began : 0;
        }
        if (to && !gpu.lost)
            window.present();
        return gpu.lost ? RENDER_LOST : RENDER_SHOWN;
    }

    Image scaled;
    VkImage from = picture_.image;
    if (as_window) {
        scaled = gpu.make_image(VK_FORMAT_R8G8B8A8_UNORM, uint32_t(width), uint32_t(height),
                                VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                                    VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
        from = scaled.image;
        std::lock_guard<std::mutex> hold(menu_lock);
        if (from)
            fit(cmd, from, scaled.format, scaled.width, scaled.height, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, true);
    } else if (picture_.width != uint32_t(width) || picture_.height != uint32_t(height)) {
        scaled = gpu.make_image(VK_FORMAT_R8G8B8A8_UNORM, uint32_t(width), uint32_t(height),
                                VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                                    VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT); // (every image gets a view, which needs it)
        from = scaled.image;
        gpu.barrier(from, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_NONE, 0,
                    TRANSFER, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        blit(cmd, picture_.image, picture_.width, picture_.height, from, 0, 0, width, height);
        gpu.barrier(from, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, TRANSFER,
                    VK_ACCESS_2_TRANSFER_WRITE_BIT, TRANSFER, VK_ACCESS_2_TRANSFER_READ_BIT);
    }
    bool good = read_back(cmd, from, pixels, uint32_t(width), uint32_t(height), 0xFF000000u);
    gpu.release(scaled);
    return good ? RENDER_SHOWN : gpu.lost ? RENDER_LOST : RENDER_NOTHING_SHOWN;
}

// The last of `cmd`: an image ready to be copied from, copied to memory with this alpha, and waited for.
bool Renderer::read_back(VkCommandBuffer cmd, VkImage from, uint32_t *pixels, uint32_t width, uint32_t height,
                         uint32_t alpha) {
    size_t count = size_t(width) * size_t(height);
    Buffer back = gpu.make_buffer(count * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, true, true);
    if (back.buffer && from) {
        VkBufferImageCopy c{};
        c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        c.imageExtent = {width, height, 1};
        vkCmdCopyImageToBuffer(cmd, from, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, back.buffer, 1, &c);
        VkMemoryBarrier2 b{};
        b.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
        b.srcStageMask = TRANSFER;
        b.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        b.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
        b.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
        VkDependencyInfo d{};
        d.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        d.memoryBarrierCount = 1;
        d.pMemoryBarriers = &b;
        vkCmdPipelineBarrier2(cmd, &d);
    }
    gpu.submit();
    gpu.wait_idle();
    bool good = back.buffer && from && !gpu.lost;
    if (good) {
        memcpy(pixels, back.memory.mapped, count * 4);
        for (size_t i = 0; i < count; i++)
            pixels[i] = (pixels[i] & 0xFFFFFFu) | alpha;
    }
    gpu.release(back);
    return good;
}

bool Renderer::newest(float t, uint32_t *pixels, int width, int height, bool as_window) {
    std::lock_guard<std::mutex> hold(drawing);
    Shot shot;
    {
        std::lock_guard<std::mutex> now(state);
        shot.now = now_;
        shot.before = before_;
        shot.kept = kept_;
    }
    shot.t = std::clamp(t, 0.0f, 1.0f);
    return picture(shot, pixels, width, height, as_window) == RENDER_SHOWN;
}

RenderShown Renderer::show(const RenderShow &what) {
    std::lock_guard<std::mutex> hold(drawing);
    Shot shot;
    {
        std::lock_guard<std::mutex> now(state);
        if (what.when > 0 && config.now) {
            shot = clock.pick(what.when, config.now());
        } else {
            shot.now = now_;
            shot.kept = kept_;
            shot.at = now_ ? now_->info.at : 0;
        }
        if (!shot.now)
            return gpu.lost ? RENDER_LOST : RENDER_NOTHING_SHOWN;
        // (what the game has taken of the hand's motion is in the frames; the rest is still to come)
        const Frame &b = *shot.now, &a = shot.before ? *shot.before : b;
        if (what.has_hand && b.hand_follows && a.hand_follows) {
            double part = double(shot.t);
            shot.turn.right = float(what.hand[0] - (a.hand[0] + (b.hand[0] - a.hand[0]) * part));
            shot.turn.up = float(what.hand[1] - (a.hand[1] + (b.hand[1] - a.hand[1]) * part));
        }
        showing.frame = shot.now->serial;
        showing.t = shot.t;
        showing.at = shot.at;
        showing.behind = what.when - shot.at;
        showing.turn[0] = shot.turn.right;
        showing.turn[1] = shot.turn.up;
    }
    return picture(shot, nullptr, 0, 0);
}

// All that play draws with, at the samples of the picture made last.
bool Renderer::all_pipelines() {
    std::lock_guard<std::mutex> hold(drawing);
    for (bool flat : {false, true})
        for (GpuBlend blend : {GPU_OPAQUE, GPU_ADD, GPU_SUBTRACT, GPU_TAKE_FRAME})
            if (!pipeline(flat, blend))
                return false;
    return true;
}

void Renderer::forget_frames() {
    std::lock_guard<std::mutex> hold(state);
    now_ = before_ = kept_ = nullptr;
    clock.clear();
}

// The newest capture there is, the frame being built included.
bool Renderer::last_capture(uint32_t *pixels, uint32_t width, uint32_t height) {
    std::lock_guard<std::mutex> hold(drawing);
    const bool building = next_ && next_->captures;
    Shot shot;
    {
        std::lock_guard<std::mutex> now(state);
        shot.now = building ? next_ : kept_;
    }
    take_settings();
    if (!shot.now || gpu.lost || !make_targets() || picture_.width != width || picture_.height != height)
        return false;
    VkCommandBuffer cmd = gpu.begin();
    flush(cmd);
    if (building || captured_ != shot.now->serial)
        record(cmd, shot);
    if (building)
        captured_ = 0; // (the frame may make another before it ends)
    VkImage from = captures_[CAPTURES].image;
    gpu.barrier(from, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT | TRANSFER, VK_ACCESS_2_TRANSFER_WRITE_BIT, TRANSFER,
                VK_ACCESS_2_TRANSFER_READ_BIT);
    if (!read_back(cmd, from, pixels, width, height, 0x80000000u))
        return false;
    cmd = gpu.begin();
    gpu.barrier(from, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, TRANSFER, 0,
                VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    gpu.submit();
    return true;
}

} // namespace
} // namespace render

using render::self;
using Hold = std::lock_guard<std::mutex>;

// ---- render.h ----

bool render_init(const RenderConfig *config) {
    if (self)
        return true;
    self = new render::Renderer;
    if (!self->init(*config)) {
        render_gpus(nullptr, 0);
        render_shutdown();
        return false;
    }
    return true;
}

void render_shutdown(void) {
    delete self;
    self = nullptr;
}

void render_set_settings(const RenderSettings *s) { self->set_settings(*s); }
void render_window_size(int width, int height) { self->window.see_size(width, height); }
float render_view_widening(void) { return self->shape() * self->fov(); }
float render_view_heightening(void) { return self->fov(); }

RenderTexture render_texture_rgba(const uint32_t *texels, int width, int height) {
    if (width <= 0 || height <= 0)
        return 0;
    Hold hold(self->state);
    return self->texture(std::vector<uint32_t>(texels, texels + size_t(width) * size_t(height)), uint32_t(width),
                         uint32_t(height), true);
}

void render_texture_forget(RenderTexture texture) {
    Hold hold(self->state);
    self->forget(texture);
}

RenderTexture render_texture_picture(const uint32_t *texels, int width, int height) {
    if (width <= 0 || height <= 0)
        return 0;
    Hold hold(self->state);
    return self->texture_picture(texels, uint32_t(width), uint32_t(height));
}

void render_texmem_upload(int block, int buffer_width, int format, int x, int y, int width, int height,
                          const void *data) {
    if (!render::TextureMemory::known(format)) {
        self->log("render: an upload of a format not known: " + std::to_string(format));
        return;
    }
    self->memory.upload(uint32_t(block), uint32_t(buffer_width), format, x, y, width, height, data);
}

void render_texmem_clear(void) { self->memory.clear(); }
bool render_texmem_loaded(uint64_t tex0) {
    render::TextureMemory::Tex0 t(tex0);
    return render::TextureMemory::known(int(t.format)) && self->memory.loaded(t);
}
void render_texmem_download(int block, int buffer_width, int format, int x, int y, int width, int height, void *data) {
    if (!render::TextureMemory::known(format)) {
        self->log("render: a download of a format not known: " + std::to_string(format));
        return;
    }
    self->memory.download(uint32_t(block), uint32_t(buffer_width), format, x, y, width, height, data);
}
void render_texmem_copy(int src_block, int src_width, int src_x, int src_y, int dst_block, int dst_width, int dst_x,
                        int dst_y, int format, int width, int height) {
    if (!render::TextureMemory::known(format)) {
        self->log("render: a copy of a format not known: " + std::to_string(format));
        return;
    }
    self->memory.copy(uint32_t(src_block), uint32_t(src_width), src_x, src_y, uint32_t(dst_block), uint32_t(dst_width),
                      dst_x, dst_y, format, width, height);
}

RenderTexture render_texture_tex0(uint64_t tex0) {
    Hold hold(self->state);
    return self->texture_tex0(tex0);
}

void render_texmem_scrolled(int block, float right, float down) { self->scrolled(block, right, down); }

RenderTexture render_capture(void) {
    if (!self->building("render_capture"))
        return 0;
    render::Frame &f = *self->next_;
    f.items.push_back({render::SceneItem::CAPTURE, f.captures});
    return render::FIRST_CAPTURE + f.captures++ % render::CAPTURES;
}

RenderTexture render_last_capture(void) { return render::LAST_CAPTURE; }

void render_texmem_state(void (*bytes)(void *, void *, size_t), void *user) { self->memory.state(bytes, user); }

bool render_read_last_capture(uint32_t *pixels, int width, int height) {
    return width > 0 && height > 0 && self->last_capture(pixels, uint32_t(width), uint32_t(height));
}

RenderMesh render_mesh_create(const RenderVertex *vertices, uint32_t vertex_count, const uint32_t *indices,
                              uint32_t index_count, const RenderMeshPart *parts, uint32_t part_count) {
    Hold hold(self->state);
    return self->make_mesh(vertices, vertex_count, indices, index_count, parts, part_count);
}
void render_mesh_update(RenderMesh mesh, const RenderVertex *vertices, uint32_t vertex_count) {
    Hold hold(self->state);
    self->update_mesh(mesh, vertices, vertex_count);
}
void render_mesh_set_texture(RenderMesh mesh, uint32_t part, RenderTexture texture) {
    Hold hold(self->state);
    self->set_mesh_texture(mesh, part, texture);
}
void render_mesh_destroy(RenderMesh mesh) {
    Hold hold(self->state);
    self->destroy_mesh(mesh);
}

void render_frame_begin(const RenderFrameInfo *info) { self->begin_frame(*info); }
void render_frame_end(void) {
    if (self->building("render_frame_end"))
        self->end();
}
void render_frame_hand(const double hand[2], bool follows) {
    if (!self->building("render_frame_hand"))
        return;
    self->next_->hand[0] = hand[0];
    self->next_->hand[1] = hand[1];
    self->next_->hand_follows = follows;
}
void render_frame_cut(void) {
    if (self->building("render_frame_cut"))
        self->next_->cut = true;
}
void render_set_fog_colour(uint8_t red, uint8_t green, uint8_t blue) { self->set_fog(red, green, blue); }
void render_use_game_fov(void) { self->use_game_fov(); }
void render_side_bars(float aspect, float in) {
    const float left = aspect / (4.0f / 3.0f);
    RenderStyle2d style{};
    style.blend = RENDER_OPAQUE;
    style.anchor = RENDER_ANCHOR_SIDES;
    style.tag = "side bars";
    for (float side : {-1.0f, 1.0f}) {
        const RenderPoint2d p[2] = {{side, 0, 0, 0, left, {0, 0, 0, 128}},
                                    {side, RENDER_SCREEN_H, in, 0, left, {0, 0, 0, 128}}};
        render_sprite(&style, p);
    }
}

RenderCameraId render_add_camera(const RenderCamera *camera, uint64_t id) {
    if (!self->building("render_add_camera"))
        return 0;
    self->next_->cameras.push_back({*camera, id});
    return RenderCameraId(self->next_->cameras.size() - 1);
}

void render_draw(const RenderInstance *instance) {
    if (self->building("render_draw"))
        self->draw(*instance);
}

void render_sprite(const RenderStyle2d *style, const RenderPoint2d corners[2]) {
    if (!self->building("render_sprite"))
        return;
    const RenderPoint2d &a = corners[0], &b = corners[1];
    RenderPoint2d p[6] = {b, b, b, b, b, b};
    const bool left[6] = {true, false, true, true, false, false}, top[6] = {true, true, false, false, true, false};
    for (int i = 0; i < 6; i++) {
        if (left[i]) {
            p[i].x = a.x;
            p[i].s = a.s;
        }
        if (top[i]) {
            p[i].y = a.y;
            p[i].t = a.t;
        }
    }
    self->flat(*style, p, 6);
}

void render_triangles(const RenderStyle2d *style, const RenderPoint2d *points, uint32_t count, bool strip) {
    if (!self->building("render_triangles") || count < 3)
        return;
    if (!strip) {
        self->flat(*style, points, count / 3 * 3);
        return;
    }
    std::vector<RenderPoint2d> list;
    for (uint32_t i = 2; i < count; i++)
        list.insert(list.end(), {points[i - 2], points[i - 1], points[i]});
    self->flat(*style, list.data(), uint32_t(list.size()));
}

bool render_present(float t) { return self->newest(t, nullptr, 0, 0); }
bool render_window_queues(void) { return self->window.queues; }
RenderShown render_show(const RenderShow *show) { return self->show(*show); }
void render_showing(RenderShowing *showing) {
    Hold hold(self->state);
    *showing = self->showing;
    showing->gpu_seconds = self->gpu.picture_seconds;
}

void render_gpu(char *out, size_t size) {
    const VkPhysicalDeviceProperties &p = self->gpu.properties;
    std::snprintf(out, size, "%s, driver %x", p.deviceName, unsigned(p.driverVersion));
}

// The left half by the 2D's way, the right by the 3D's
bool render_draws(void) {
    const char *not_on = render::fault("draws");
    if (not_on && strstr(self->gpu.properties.deviceName, not_on))
        return false;
    if (self->has_window && !self->window.works()) {
        self->log("render: it starts, but the window gets no pictures");
        self->gpu.lose(render::Gpu::Lost::WINDOW);
        return false;
    }
    constexpr int W = 64, H = 48;
    static const float identity[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    static const uint32_t index[6] = {0, 1, 2, 2, 1, 3};
    std::vector<uint32_t> seen(W * H);
    RenderFrameInfo info{};
    RenderStyle2d style{};
    const RenderPoint2d corners[2] = {{0, 0, 0, 0, 1, {0, 200, 0, 128}}, {320, RENDER_SCREEN_H, 1, 1, 1, {0, 200, 0, 128}}};
    RenderCamera camera{};
    memcpy(camera.view, identity, sizeof identity);
    camera.focal[0] = 512;
    camera.focal[1] = 256;
    camera.centre[0] = RENDER_SCREEN_W / 2;
    camera.centre[1] = RENDER_SCREEN_H / 2;
    camera.z_scale = 1 << 20;
    RenderVertex corner[4]{};
    for (int i = 0; i < 4; i++) {
        corner[i].position[0] = i & 1 ? 600.0f : 0.0f;
        corner[i].position[1] = i & 2 ? 400.0f : -400.0f;
        corner[i].position[2] = 1000;
        corner[i].normal[2] = -1;
        corner[i].colour[0] = 200;
        corner[i].colour[3] = 128;
    }
    RenderMeshPart part{};
    part.index_count = 6;
    RenderMesh mesh = render_mesh_create(corner, 4, index, 6, &part, 1);
    RenderInstance in{};
    in.mesh = mesh;
    in.bones = &identity;
    in.bone_count = 1;
    in.shade = RENDER_SHADE_VERTEX;
    in.state.depth_write = true;
    in.tint[0] = in.tint[1] = in.tint[2] = in.tint[3] = 1;
    in.fog[0] = 255;

    render_frame_begin(&info);
    render_sprite(&style, corners);
    in.camera = render_add_camera(&camera, 1);
    render_draw(&in);
    render_frame_end();
    bool good = render_read_picture(1, seen.data(), W, H) && self->all_pipelines();
    render_mesh_destroy(mesh);
    self->forget_frames();
    const uint32_t left = seen[H / 2 * W + W / 2 - 4], right = seen[H / 2 * W + W / 2 + 4];
    good = good && (left >> 8 & 255) > 100 && (left & 255) < 50 && (right & 255) > 100 && (right >> 8 & 255) < 50;
    if (!good)
        self->log("render: it starts, but does not draw");
    return good;
}

bool render_restart(const char *gpu) {
    static RenderConfig config; // (kept, with the rest, where a start fails and another is tried)
    static RenderSettings settings;
    static render::TextureMemory memory;
    if (self) {
        config = self->config;
        settings = self->asked();
        memory = std::move(self->memory);
        render_shutdown();
    }
    if (gpu)
        config.gpu = gpu;
    if (!render_init(&config))
        return false;
    self->memory = std::move(memory);
    self->set_settings(settings);
    return true;
}

bool render_lost_for_memory(void) { return self && self->gpu.lost_to == render::Gpu::Lost::MEMORY; }

bool render_lost_to_itself(void) { return !self || self->gpu.lost_to == render::Gpu::Lost::DEVICE; }

const char *render_lost_to(void) {
    const render::Gpu::Lost to = self ? self->gpu.lost_to.load() : render::Gpu::Lost::DEVICE;
    return to == render::Gpu::Lost::MEMORY   ? "ran out of memory"
           : to == render::Gpu::Lost::WINDOW ? "could not show its pictures in the window"
                                             : "stopped answering";
}
bool render_read_picture(float t, uint32_t *pixels, int width, int height) {
    return width > 0 && height > 0 && self->newest(t, pixels, width, height);
}
void render_picture_size(int *width, int *height) { self->picture_size(self->asked(), *width, *height); }

void render_ui(const void *ui_frame) {
    if (!self)
        return;
    Hold hold(self->menu_lock);
    self->menu.set(static_cast<const ui::Frame *>(ui_frame));
}

bool render_read_window(float t, uint32_t *pixels, int width, int height) {
    return width > 0 && height > 0 && self->newest(t, pixels, width, height, true);
}

void render_stats(RenderStats *stats) {
    Hold hold(self->state);
    self->count();
    *stats = self->stats;
}

const char *render_gpu_name(void) { return self->gpu.properties.deviceName; }

bool render_gpu_is_the_processors(void) {
    return self->gpu.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
}

uint32_t render_gpus(const char **names, uint32_t room) {
    static std::vector<std::string> all; // (known still where the one chosen did not start)
    if (self)
        all = self->gpu.usable;
    for (uint32_t i = 0; i < room && i < all.size(); i++)
        names[i] = all[i].c_str();
    return uint32_t(all.size());
}

uint32_t render_tags(RenderTag *tags, uint32_t room) { return self->tags(tags, room); }
