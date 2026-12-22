/* The player menu over the native renderer's picture (ui.cpp). It is drawn on the window's own picture, after the
 * game's was scaled to it, so it has the window's resolution whatever the game's picture has; render_read_picture
 * never has it in it. */
#ifndef PORT_RENDER_UI_H
#define PORT_RENDER_UI_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* What render_present draws over the game's picture from now on: a ui::Frame (ui_frame.h), read during the call; NULL:
 * nothing. Its new textures are taken over, so each frame that was made must be given once. */
void render_ui(const void *ui_frame);

/* The picture a window of that size would show: the game's as large as fits, black around it, and render_ui's over it.
 * RGBA, rows from the top. False if there is no frame yet. */
bool render_read_window(float t, uint32_t *pixels, int width, int height);

#ifdef __cplusplus
}

#include "gpu.h"
#include "ui_frame.h"

#include <map>
#include <unordered_map>

namespace render {

class UiDrawer {
public:
    void attach(Gpu *gpu) { gpu_ = gpu; }
    // Before the Gpu goes
    void drop();
    void set(const ui::Frame *frame);
    bool showing() const { return !frame_.draws.empty(); }
    // Draws it on an image in the colour attachment layout. Outside a rendering pass.
    void draw(VkCommandBuffer cmd, VkImage image, VkFormat format, uint32_t width, uint32_t height);

private:
    struct Texture {
        Image image;
        VkDescriptorSet set = VK_NULL_HANDLE;
    };
    bool make_layouts();
    VkPipeline pipeline(VkFormat format);
    void upload(VkCommandBuffer cmd);
    void release(ui::TextureId id);

    Gpu *gpu_ = nullptr;
    ui::Frame frame_; // the draws to show; its uploads wait here until there is a command buffer
    std::vector<ui::TextureId> releases_;
    std::unordered_map<ui::TextureId, Texture> textures_;
    VkDescriptorSetLayout set_layout_ = VK_NULL_HANDLE;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    VkSampler sampler_ = VK_NULL_HANDLE;
    std::map<VkFormat, VkPipeline> pipelines_;
};

} // namespace render
#endif
#endif
