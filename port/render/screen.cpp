#include "screen.h"

#include "flat_pipeline.h"

#include "fullscreen_vert.h"
#include "screen_crt_curved_frag.h"
#include "screen_crt_frag.h"
#include "screen_hyllian_frag.h"
#include "screen_hyllian_lines_frag.h"
#include "screen_retro_frag.h"
#include "screen_scanlines_frag.h"
#include "screen_sharpen_frag.h"

#include <algorithm>
#include <cmath>

namespace render {

namespace {

constexpr VkFormat LINES_FORMAT = VK_FORMAT_R16G16B16A16_SFLOAT; // (linear light)
constexpr VkPipelineStageFlags2 DRAWN = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;

const ShaderCode SHADERS[ScreenDrawer::SHARPEN + 1] = {
    {nullptr, 0}, // PORT_SCREEN_OFF
    {screen_scanlines_frag, sizeof screen_scanlines_frag},
    {screen_crt_frag, sizeof screen_crt_frag},
    {screen_crt_curved_frag, sizeof screen_crt_curved_frag},
    {screen_hyllian_frag, sizeof screen_hyllian_frag},
    {screen_retro_frag, sizeof screen_retro_frag},
    {screen_sharpen_frag, sizeof screen_sharpen_frag},
};

// Hyllian's PHOSPHOR_LAYOUT for each PORT_CRT_MASK_
constexpr float HYLLIAN_MASKS[PORT_CRT_MASK_COUNT] = {0, 2, 4, 11, 14, 7, 10, 15};

} // namespace

// shaders/screen.glsl's ScreenConstants. (Vulkan promises room for 128 bytes and no more.)
struct ScreenDrawer::Constants {
    float rect[4];
    float grid[2];
    float rows_per_beam;
    float mask, curvature, scanlines, brightness;
    PortRetroLook retro;
    float time;
};

ScreenGrid screen_grid(float aspect, uint32_t height) {
    constexpr uint32_t LINES = 448, LEAST_PIXELS_A_BEAM = 3;
    const float columns = std::max(1.0f, std::round(640 * aspect * 3 / 4));
    if (height >= LEAST_PIXELS_A_BEAM * LINES)
        return {columns, LINES, 1};
    return {columns, LINES / 2, 2};
}

bool ScreenDrawer::make_layouts() {
    if (layout_)
        return true;
    static_assert(sizeof(Constants) == 124, "screen.glsl's ScreenConstants");
    VkSamplerCreateInfo sampler{};
    sampler.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO; // (nearest, and only texelFetch reads with it)
    VkDescriptorSetLayoutBinding binding{};
    binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutCreateInfo set{};
    set.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    set.bindingCount = 1;
    set.pBindings = &binding;
    constexpr uint32_t MOST_SETS = 4 * (Gpu::SLOTS + 1); // (two a picture, freed when the picture is done)
    VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, MOST_SETS};
    VkDescriptorPoolCreateInfo pool{};
    pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    pool.maxSets = MOST_SETS;
    pool.poolSizeCount = 1;
    pool.pPoolSizes = &size;
    if ((!sampler_ && !gpu_->ok(vkCreateSampler(gpu_->device, &sampler, nullptr, &sampler_), "vkCreateSampler")) ||
        (!set_layout_ && !gpu_->ok(vkCreateDescriptorSetLayout(gpu_->device, &set, nullptr, &set_layout_),
                                   "vkCreateDescriptorSetLayout")) ||
        (!pool_ && !gpu_->ok(vkCreateDescriptorPool(gpu_->device, &pool, nullptr, &pool_), "vkCreateDescriptorPool")))
        return false;
    VkPushConstantRange range{VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(Constants)};
    VkPipelineLayoutCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    info.setLayoutCount = 1;
    info.pSetLayouts = &set_layout_;
    info.pushConstantRangeCount = 1;
    info.pPushConstantRanges = &range;
    return gpu_->ok(vkCreatePipelineLayout(gpu_->device, &info, nullptr, &layout_), "vkCreatePipelineLayout");
}

bool ScreenDrawer::ready(int shader, VkFormat format) {
    if (shader <= PORT_SCREEN_OFF || shader > SHARPEN || !make_layouts())
        return false;
    const ShaderCode corners{fullscreen_vert, sizeof fullscreen_vert};
    VkPipeline &p = pipelines_[format][size_t(shader)];
    if (!p)
        p = make_flat_pipeline(*gpu_, layout_, corners, SHADERS[shader], format, false, "a screen shader's pipeline");
    if (shader == PORT_SCREEN_CRT_HYLLIAN && !lines_pipeline_)
        lines_pipeline_ =
            make_flat_pipeline(*gpu_, layout_, corners, {screen_hyllian_lines_frag, sizeof screen_hyllian_lines_frag},
                               LINES_FORMAT, false, "a screen shader's pipeline");
    return p && (shader != PORT_SCREEN_CRT_HYLLIAN || lines_pipeline_);
}

VkDescriptorSet ScreenDrawer::reading(const Image &image) {
    VkDescriptorSetAllocateInfo want{};
    want.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    want.descriptorPool = pool_;
    want.descriptorSetCount = 1;
    want.pSetLayouts = &set_layout_;
    VkDescriptorSet set = VK_NULL_HANDLE;
    if (!gpu_->ok(vkAllocateDescriptorSets(gpu_->device, &want, &set), "vkAllocateDescriptorSets"))
        return VK_NULL_HANDLE;
    gpu_->later([device = gpu_->device, pool = pool_, set] { vkFreeDescriptorSets(device, pool, 1, &set); });
    VkDescriptorImageInfo info{sampler_, image.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = set;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &info;
    vkUpdateDescriptorSets(gpu_->device, 1, &write, 0, nullptr);
    return set;
}

void ScreenDrawer::pass(VkCommandBuffer cmd, VkPipeline pipeline, VkImageView to, uint32_t width, uint32_t height,
                        VkRect2D place, const Image &from, Constants constants) {
    VkRenderingAttachmentInfo colour{};
    colour.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colour.imageView = to;
    colour.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colour.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo info{};
    info.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    info.renderArea = {{0, 0}, {width, height}};
    info.layerCount = 1;
    info.colorAttachmentCount = 1;
    info.pColorAttachments = &colour;
    const VkDescriptorSet set = reading(from);
    vkCmdBeginRendering(cmd, &info);
    if (set) {
        constants.rect[0] = float(place.offset.x);
        constants.rect[1] = float(place.offset.y);
        constants.rect[2] = float(place.extent.width);
        constants.rect[3] = float(place.extent.height);
        const VkViewport viewport{constants.rect[0], constants.rect[1], constants.rect[2], constants.rect[3], 0, 1};
        vkCmdSetViewport(cmd, 0, 1, &viewport);
        vkCmdSetScissor(cmd, 0, 1, &place);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 1, &set, 0, nullptr);
        vkCmdPushConstants(cmd, layout_, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof constants, &constants);
        vkCmdDraw(cmd, 3, 1, 0, 0);
    }
    vkCmdEndRendering(cmd);
}

bool ScreenDrawer::draw(VkCommandBuffer cmd, int shader, const PortScreenLook &look, float sharpening,
                        const Image &picture, float aspect, double seconds, VkImage to, VkFormat format, uint32_t width,
                        uint32_t height, VkRect2D place) {
    if (!ready(shader, format))
        return false;
    const ScreenGrid grid = screen_grid(aspect, place.extent.height);
    if (began_ < 0)
        began_ = seconds;
    Constants constants{};
    constants.grid[0] = grid.columns;
    constants.grid[1] = grid.beams;
    constants.rows_per_beam = grid.lines_a_beam;
    constants.mask = HYLLIAN_MASKS[std::clamp(look.mask, 0, PORT_CRT_MASK_COUNT - 1)];
    constants.curvature = look.curvature ? 1.0f : 0.0f;
    constants.scanlines = look.scanlines;
    constants.brightness = shader == SHARPEN ? sharpening : look.brightness;
    constants.retro = look.retro;
    constants.time = float(seconds - began_);

    const Image *from = &picture;
    if (shader == PORT_SCREEN_CRT_HYLLIAN) {
        const uint32_t beams = uint32_t(grid.beams);
        if (lines_.width != place.extent.width || lines_.height != beams) {
            gpu_->release(lines_);
            lines_ = gpu_->make_image(LINES_FORMAT, place.extent.width, beams,
                                      VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT);
        }
        if (!lines_.image)
            return false;
        gpu_->barrier(lines_.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                      VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0, DRAWN, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);
        pass(cmd, lines_pipeline_, lines_.view, lines_.width, beams, {{0, 0}, {lines_.width, beams}}, picture, constants);
        gpu_->barrier(lines_.image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                      DRAWN, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                      VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        from = &lines_;
    }

    VkImageViewCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    info.image = to;
    info.viewType = VK_IMAGE_VIEW_TYPE_2D;
    info.format = format;
    info.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkImageView view = VK_NULL_HANDLE;
    if (!gpu_->ok(vkCreateImageView(gpu_->device, &info, nullptr, &view), "vkCreateImageView"))
        return false;
    gpu_->later([this, view] { vkDestroyImageView(gpu_->device, view, nullptr); });
    pass(cmd, pipelines_[format][size_t(shader)], view, width, height, place, *from, constants);
    return true;
}

void ScreenDrawer::drop() {
    if (!gpu_ || !gpu_->device)
        return;
    gpu_->wait_idle();
    gpu_->release(lines_);
    for (auto &of_format : pipelines_)
        for (VkPipeline p : of_format.second)
            vkDestroyPipeline(gpu_->device, p, nullptr);
    pipelines_.clear();
    vkDestroyPipeline(gpu_->device, lines_pipeline_, nullptr);
    vkDestroyPipelineLayout(gpu_->device, layout_, nullptr);
    VkDescriptorPool pool = pool_;
    VkDevice device = gpu_->device;
    gpu_->later([device, pool] { vkDestroyDescriptorPool(device, pool, nullptr); }); // (after the sets waiting to be freed)
    vkDestroyDescriptorSetLayout(gpu_->device, set_layout_, nullptr);
    vkDestroySampler(gpu_->device, sampler_, nullptr);
    lines_pipeline_ = VK_NULL_HANDLE;
    layout_ = VK_NULL_HANDLE;
    pool_ = VK_NULL_HANDLE;
    set_layout_ = VK_NULL_HANDLE;
    sampler_ = VK_NULL_HANDLE;
}

} // namespace render
