// The finished picture onto the window by a shader, in place of a plain copy: the screen shaders
// (port/include/port/screen_look.h) and sharpening. After Holyland (github.com/verdite-project/holyland):
// port/platform/present_vk_screen.cpp and screen_shader.c.
//
// Each is one triangle over the picture's place, whose fragment shader reads the picture's texels. Hyllian's CRT has a
// pass before it: the picture filtered along each of the tube's beams into an image as wide as the picture's place and as
// high as there are beams, which the second reads.
#pragma once

#include "gpu.h"

#include "../include/port/screen_look.h"

#include <array>
#include <map>

namespace render {

// The grid the shaders draw on: the game's columns, and its 448 lines as beams. Every line is a beam where the picture
// has 3 window pixels a line or more; below that a beam is two lines, averaged, so that the gaps between them still show.
struct ScreenGrid {
    float columns, beams, lines_a_beam;
};
ScreenGrid screen_grid(float aspect, uint32_t height);

class ScreenDrawer {
public:
    static constexpr int SHARPEN = PORT_SCREEN_COUNT; // (after the screen shaders)

    void attach(Gpu *gpu) { gpu_ = gpu; }
    // Before the Gpu goes
    void drop();
    // Whether `shader` (PORT_SCREEN_, or SHARPEN) can draw onto that format: makes its pipelines the first time.
    bool ready(int shader, VkFormat format);
    // Onto `to` (width x height, in the colour attachment layout), black but for `place`. `picture` is in the shader's
    // reading layout. Outside a rendering pass. False: nothing was drawn.
    bool draw(VkCommandBuffer cmd, int shader, const PortScreenLook &look, float sharpening, const Image &picture,
              float aspect, double seconds, VkImage to, VkFormat format, uint32_t width, uint32_t height, VkRect2D place);

private:
    struct Constants;
    bool make_layouts();
    VkDescriptorSet reading(const Image &image);
    void pass(VkCommandBuffer cmd, VkPipeline pipeline, VkImageView to, uint32_t width, uint32_t height, VkRect2D place,
              const Image &from, Constants constants);

    Gpu *gpu_ = nullptr;
    VkDescriptorSetLayout set_layout_ = VK_NULL_HANDLE;
    VkPipelineLayout layout_ = VK_NULL_HANDLE;
    VkDescriptorPool pool_ = VK_NULL_HANDLE;
    VkSampler sampler_ = VK_NULL_HANDLE;
    std::map<VkFormat, std::array<VkPipeline, SHARPEN + 1>> pipelines_;
    VkPipeline lines_pipeline_ = VK_NULL_HANDLE; // Hyllian's first
    Image lines_;
    double began_ = -1;
};

} // namespace render
