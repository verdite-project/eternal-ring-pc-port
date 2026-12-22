// The window's pictures (its swapchain). Without SDL built in, there is no window and every call says so.
#pragma once

#include "gpu.h"

#include <chrono>

namespace render {

class Window {
public:
    // For Gpu::init: what the window needs of Vulkan. False if this build has no window support.
    static bool prepare(void *sdl_window, GpuConfig &config);
    // The same for a window that is nowhere (tests): a swapchain on VK_EXT_headless_surface.
    static bool prepare_nowhere(GpuConfig &config);

    void attach(Gpu *gpu, void *sdl_window);
    void detach();
    // adaptive: every picture in its turn, each shown as it comes by a screen that waits for it
    void set_vsync(bool on, bool adaptive);
    // Its size in pixels, as the thread that owns the window last saw it; 0 when it is minimised.
    void see_size(int w, int h) {
        seen_w_ = w;
        seen_h_ = h;
    }
    void size(int &w, int &h) const {
        w = seen_w_;
        h = seen_h_;
    }

    // The next picture's image, or null when there is none to draw to now: it waits a tenth of a second at the most, as
    // some systems give none for as long as a window is hidden.
    // One that cannot be made for a while loses the device: starting again makes the window's surface anew.
    VkImage acquire(VkSemaphore &ready, VkSemaphore &drawn);
    // False: it has a size, and its pictures cannot be made.
    bool works();
    void present();
    uint32_t width = 0, height = 0;
    VkFormat format = VK_FORMAT_UNDEFINED;
    std::atomic<bool> queues{true}; // FIFO: every picture is shown, one a refresh
    bool attachable = false; // its images can be drawn on (the menu), not only copied to

private:
    enum class Made { YES, NOT_NOW, FAILED };
    Made make();
    void drop();

    Gpu *gpu_ = nullptr;
    std::atomic<int> seen_w_{0}, seen_h_{0};
    int made_for_w_ = 0, made_for_h_ = 0;
    bool failing_ = false;
    std::chrono::steady_clock::time_point failing_since_;
    VkSwapchainKHR chain_ = VK_NULL_HANDLE;
    std::vector<VkImage> images_;
    std::vector<VkSemaphore> drawn_;
    VkSemaphore ready_[Gpu::SLOTS] = {};
    uint32_t image_ = 0;
    bool vsync_ = true, adaptive_ = false, stale_ = true;
};

} // namespace render
