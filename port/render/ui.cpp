// The player menu over the picture (ui.h)
#include "ui.h"

#include "ui_frag.h"
#include "ui_vert.h"

#include <algorithm>
#include <cstring>

namespace render {

namespace {

constexpr uint32_t MOST_TEXTURES = 1024;
constexpr ui::TextureId NO_TEXTURE = 0; // a draw's with none (ui_frame.h)

struct Push {
    VkDeviceAddress vertices, indices;
    float move[2];
    float size[2];
};

} // namespace

bool UiDrawer::make_layouts() {
    if (layout_)
        return true;
    VkSamplerCreateInfo sampler{};
    sampler.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    sampler.magFilter = sampler.minFilter = VK_FILTER_LINEAR;
    sampler.addressModeU = sampler.addressModeV = sampler.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    VkDescriptorSetLayoutBinding binding{};
    binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    VkDescriptorSetLayoutCreateInfo set{};
    set.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    set.bindingCount = 1;
    set.pBindings = &binding;
    VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, MOST_TEXTURES};
    VkDescriptorPoolCreateInfo pool{};
    pool.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    pool.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
    pool.maxSets = MOST_TEXTURES;
    pool.poolSizeCount = 1;
    pool.pPoolSizes = &size;
    if (!gpu_->ok(vkCreateSampler(gpu_->device, &sampler, nullptr, &sampler_), "vkCreateSampler") ||
        !gpu_->ok(vkCreateDescriptorSetLayout(gpu_->device, &set, nullptr, &set_layout_), "vkCreateDescriptorSetLayout") ||
        !gpu_->ok(vkCreateDescriptorPool(gpu_->device, &pool, nullptr, &pool_), "vkCreateDescriptorPool"))
        return false;
    VkPushConstantRange range{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(Push)};
    VkPipelineLayoutCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    info.setLayoutCount = 1;
    info.pSetLayouts = &set_layout_;
    info.pushConstantRangeCount = 1;
    info.pPushConstantRanges = &range;
    return gpu_->ok(vkCreatePipelineLayout(gpu_->device, &info, nullptr, &layout_), "vkCreatePipelineLayout");
}

VkPipeline UiDrawer::pipeline(VkFormat format) {
    auto found = pipelines_.find(format);
    if (found != pipelines_.end())
        return found->second;
    VkPipelineShaderStageCreateInfo stages[2]{};
    const uint32_t *code[2] = {ui_vert, ui_frag};
    const size_t bytes[2] = {sizeof ui_vert, sizeof ui_frag};
    for (int i = 0; i < 2; i++) {
        VkShaderModuleCreateInfo module{};
        module.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        module.codeSize = bytes[i];
        module.pCode = code[i];
        stages[i].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[i].pName = "main";
        stages[i].stage = i ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_VERTEX_BIT;
        gpu_->ok(vkCreateShaderModule(gpu_->device, &module, nullptr, &stages[i].module), "vkCreateShaderModule");
    }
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
    VkPipelineMultisampleStateCreateInfo multi{};
    multi.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multi.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState at{};
    at.blendEnable = VK_TRUE; // (premultiplied)
    at.srcColorBlendFactor = at.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    at.dstColorBlendFactor = at.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    at.colorBlendOp = at.alphaBlendOp = VK_BLEND_OP_ADD;
    at.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT;
    VkPipelineColorBlendStateCreateInfo blending{};
    blending.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    blending.attachmentCount = 1;
    blending.pAttachments = &at;
    VkDynamicState states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dynamic{};
    dynamic.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = states;
    VkPipelineRenderingCreateInfo rendering{};
    rendering.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachmentFormats = &format;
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
    info.pColorBlendState = &blending;
    info.pDynamicState = &dynamic;
    info.layout = layout_;
    VkPipeline p = VK_NULL_HANDLE;
    gpu_->ok(vkCreateGraphicsPipelines(gpu_->device, VK_NULL_HANDLE, 1, &info, nullptr, &p), "the menu's pipeline");
    for (auto &s : stages)
        vkDestroyShaderModule(gpu_->device, s.module, nullptr);
    return pipelines_[format] = p;
}

void UiDrawer::set(const ui::Frame *frame) {
    // (a frame no picture was made of leaves its textures and releases waiting)
    releases_.insert(releases_.end(), frame_.releases.begin(), frame_.releases.end());
    if (!frame) {
        frame_.draws.clear();
        frame_.releases.clear();
        return;
    }
    std::vector<ui::TextureUpload> waiting = std::move(frame_.uploads);
    waiting.insert(waiting.end(), frame->uploads.begin(), frame->uploads.end());
    frame_ = *frame;
    frame_.uploads = std::move(waiting);
}

void UiDrawer::release(ui::TextureId id) {
    auto found = textures_.find(id);
    if (found == textures_.end())
        return;
    if (VkDescriptorSet set = found->second.set)
        gpu_->later([this, set] { vkFreeDescriptorSets(gpu_->device, pool_, 1, &set); });
    gpu_->release(found->second.image);
    textures_.erase(found);
}

void UiDrawer::upload(VkCommandBuffer cmd) {
    constexpr VkPipelineStageFlags2 COPY = VK_PIPELINE_STAGE_2_COPY_BIT;
    // What has no texture is drawn with a white one: the shader's descriptor must always be bound
    if (!textures_.count(NO_TEXTURE)) {
        ui::TextureUpload white;
        white.id = NO_TEXTURE;
        white.width = white.height = 1;
        white.rgba = {255, 255, 255, 255};
        frame_.uploads.push_back(white);
    }
    for (const ui::TextureUpload &u : frame_.uploads) {
        // (one made and let go of before any picture was: never drawn)
        if (std::find(releases_.begin(), releases_.end(), u.id) != releases_.end())
            continue;
        Texture t;
        t.image = gpu_->make_image(VK_FORMAT_R8G8B8A8_UNORM, uint32_t(u.width), uint32_t(u.height),
                                   VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT);
        VkDescriptorSetAllocateInfo want{};
        want.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        want.descriptorPool = pool_;
        want.descriptorSetCount = 1;
        want.pSetLayouts = &set_layout_;
        if (!t.image.image || !gpu_->ok(vkAllocateDescriptorSets(gpu_->device, &want, &t.set), "the menu's textures")) {
            gpu_->release(t.image);
            continue;
        }
        Span bytes = gpu_->span(u.rgba.size());
        if (!bytes.buffer) // (lost: nothing of this is submitted, and all begins anew)
            return;
        memcpy(bytes.data, u.rgba.data(), u.rgba.size());
        gpu_->barrier(t.image.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                      VK_PIPELINE_STAGE_2_NONE, 0, COPY, VK_ACCESS_2_TRANSFER_WRITE_BIT);
        VkBufferImageCopy c{};
        c.bufferOffset = bytes.offset;
        c.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
        c.imageExtent = {uint32_t(u.width), uint32_t(u.height), 1};
        vkCmdCopyBufferToImage(cmd, bytes.buffer, t.image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
        gpu_->barrier(t.image.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                      COPY, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
                      VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        VkDescriptorImageInfo image{sampler_, t.image.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet write{};
        write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        write.dstSet = t.set;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        write.pImageInfo = &image;
        vkUpdateDescriptorSets(gpu_->device, 1, &write, 0, nullptr);
        textures_[u.id] = t;
    }
    frame_.uploads.clear();
    for (ui::TextureId id : releases_)
        release(id);
    releases_.clear();
}

void UiDrawer::draw(VkCommandBuffer cmd, VkImage image, VkFormat format, uint32_t width, uint32_t height) {
    if (!showing() || frame_.vertices.empty() || !make_layouts())
        return;
    VkPipeline with = pipeline(format);
    if (!with)
        return;
    upload(cmd);

    Span vertices = gpu_->span(frame_.vertices.size() * sizeof(ui::Vertex));
    memcpy(vertices.data, frame_.vertices.data(), frame_.vertices.size() * sizeof(ui::Vertex));
    Span indices = gpu_->span(frame_.indices.size() * 4);
    if (!vertices.buffer || !indices.buffer)
        return;
    auto *index = reinterpret_cast<uint32_t *>(indices.data);
    for (const ui::Draw &d : frame_.draws)
        for (uint32_t i = 0; i < d.index_count; i++)
            index[d.first_index + i] = frame_.indices[d.first_index + i] + d.vertex_offset;

    VkImageViewCreateInfo view_info{};
    view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view_info.image = image;
    view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view_info.format = format;
    view_info.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkImageView view = VK_NULL_HANDLE;
    if (!gpu_->ok(vkCreateImageView(gpu_->device, &view_info, nullptr, &view), "vkCreateImageView"))
        return;
    gpu_->later([this, view] { vkDestroyImageView(gpu_->device, view, nullptr); });

    VkRenderingAttachmentInfo colour{};
    colour.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colour.imageView = view;
    colour.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    colour.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    colour.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo pass{};
    pass.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    pass.renderArea = {{0, 0}, {width, height}};
    pass.layerCount = 1;
    pass.colorAttachmentCount = 1;
    pass.pColorAttachments = &colour;
    vkCmdBeginRendering(cmd, &pass);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, with);
    VkViewport viewport{0, 0, float(width), float(height), 0, 1};
    vkCmdSetViewport(cmd, 0, 1, &viewport);
    // The window can be a step ahead of the frame while it is resized: all is stretched to it.
    float across = float(width) / float(std::max(frame_.width, 1)), down = float(height) / float(std::max(frame_.height, 1));
    for (const ui::Draw &d : frame_.draws) {
        VkRect2D clip{{0, 0}, {width, height}};
        if (d.clipped) {
            int x0 = std::clamp(int(float(d.clip.x) * across), 0, int(width));
            int y0 = std::clamp(int(float(d.clip.y) * down), 0, int(height));
            int x1 = std::clamp(int(float(d.clip.x + d.clip.width) * across + 0.5f), x0, int(width));
            int y1 = std::clamp(int(float(d.clip.y + d.clip.height) * down + 0.5f), y0, int(height));
            clip = {{x0, y0}, {uint32_t(x1 - x0), uint32_t(y1 - y0)}};
        }
        auto texture = textures_.find(d.texture);
        if (texture == textures_.end() || !clip.extent.width || !clip.extent.height)
            continue;
        vkCmdSetScissor(cmd, 0, 1, &clip);
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout_, 0, 1, &texture->second.set, 0, nullptr);
        Push push{vertices.address,
                  indices.address + VkDeviceSize(d.first_index) * 4,
                  {d.translate_x, d.translate_y},
                  {float(std::max(frame_.width, 1)), float(std::max(frame_.height, 1))}};
        vkCmdPushConstants(cmd, layout_, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof push,
                           &push);
        vkCmdDraw(cmd, d.index_count, 1, 0, 0);
    }
    vkCmdEndRendering(cmd);
}

void UiDrawer::drop() {
    if (!gpu_ || !gpu_->device)
        return;
    gpu_->wait_idle();
    for (auto &t : textures_)
        gpu_->release(t.second.image);
    textures_.clear();
    for (auto &p : pipelines_)
        vkDestroyPipeline(gpu_->device, p.second, nullptr);
    pipelines_.clear();
    vkDestroyPipelineLayout(gpu_->device, layout_, nullptr);
    VkDescriptorPool pool = pool_;
    VkDevice device = gpu_->device;
    gpu_->later([device, pool] { vkDestroyDescriptorPool(device, pool, nullptr); }); // (after the sets waiting to be freed)
    vkDestroyDescriptorSetLayout(gpu_->device, set_layout_, nullptr);
    vkDestroySampler(gpu_->device, sampler_, nullptr);
    layout_ = VK_NULL_HANDLE;
}

} // namespace render
