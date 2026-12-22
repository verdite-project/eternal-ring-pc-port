// The window's pictures (its swapchain). Without SDL built in, there is no window and every call says so.
#pragma once

#include "gpu.h"

namespace render {

class Window {
public:
    // For Gpu::init: what the window needs of Vulkan. False if this build has no window support.
    static bool prepare(void *sdl_window, GpuConfig &config);

    void attach(Gpu *gpu, void *sdl_window);
    void detach();
    void set_vsync(bool on);
    // Its size in pixels; 0 when it is minimised.
    void size(int &w, int &h) const;

    // The next picture's image, or null when there is none to draw to now.
    VkImage acquire(VkSemaphore &ready, VkSemaphore &drawn);
    void present();
    uint32_t width = 0, height = 0;
    VkFormat format = VK_FORMAT_UNDEFINED;
    bool attachable = false; // its images can be drawn on (the menu), not only copied to

private:
    bool make();
    void drop();

    Gpu *gpu_ = nullptr;
    void *sdl_ = nullptr;
    VkSwapchainKHR chain_ = VK_NULL_HANDLE;
    std::vector<VkImage> images_;
    std::vector<VkSemaphore> drawn_;
    VkSemaphore ready_[Gpu::SLOTS] = {};
    uint32_t image_ = 0;
    bool vsync_ = true, stale_ = true;
};

} // namespace render
