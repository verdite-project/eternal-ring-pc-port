#include "window.h"

#include <algorithm>

#ifdef RENDER_SDL
#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#endif

namespace render {

bool Window::prepare(void *sdl_window, GpuConfig &config) {
#ifdef RENDER_SDL
    Uint32 n = 0;
    const char *const *names = SDL_Vulkan_GetInstanceExtensions(&n);
    if (!names) {
        config.log(std::string("render: ") + SDL_GetError());
        return false;
    }
    config.instance_extensions.assign(names, names + n);
    auto log = config.log;
    config.make_surface = [sdl_window, log](VkInstance instance) {
        VkSurfaceKHR s = VK_NULL_HANDLE;
        if (!SDL_Vulkan_CreateSurface(static_cast<SDL_Window *>(sdl_window), instance, nullptr, &s))
            log(std::string("render: ") + SDL_GetError());
        return s;
    };
    return true;
#else
    (void)sdl_window;
    config.log("render: built without window support");
    return false;
#endif
}

bool Window::prepare_nowhere(GpuConfig &config) {
    config.instance_extensions = {VK_KHR_SURFACE_EXTENSION_NAME, VK_EXT_HEADLESS_SURFACE_EXTENSION_NAME};
    config.make_surface = [](VkInstance instance) {
        VkSurfaceKHR s = VK_NULL_HANDLE;
        VkHeadlessSurfaceCreateInfoEXT info{};
        info.sType = VK_STRUCTURE_TYPE_HEADLESS_SURFACE_CREATE_INFO_EXT;
        if (vkCreateHeadlessSurfaceEXT)
            vkCreateHeadlessSurfaceEXT(instance, &info, nullptr, &s);
        return s;
    };
    return true;
}

void Window::attach(Gpu *gpu, void *sdl_window) {
    gpu_ = gpu;
    int w = 640, h = 480;
#ifdef RENDER_SDL
    if (sdl_window)
        SDL_GetWindowSizeInPixels(static_cast<SDL_Window *>(sdl_window), &w, &h);
#else
    (void)sdl_window;
#endif
    see_size(w, h);
    for (VkSemaphore &s : ready_) {
        VkSemaphoreCreateInfo info{};
        info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        gpu_->ok(vkCreateSemaphore(gpu_->device, &info, nullptr, &s), "vkCreateSemaphore");
    }
}

void Window::drop() {
    gpu_->wait_idle();
    for (VkSemaphore s : drawn_)
        vkDestroySemaphore(gpu_->device, s, nullptr);
    drawn_.clear();
    images_.clear();
}

void Window::detach() {
    if (!gpu_)
        return;
    drop();
    if (chain_)
        vkDestroySwapchainKHR(gpu_->device, chain_, nullptr);
    for (VkSemaphore s : ready_)
        vkDestroySemaphore(gpu_->device, s, nullptr);
    gpu_ = nullptr;
    chain_ = VK_NULL_HANDLE;
}

void Window::set_vsync(bool on, bool adaptive) {
    stale_ |= on != vsync_ || adaptive != adaptive_;
    vsync_ = on;
    adaptive_ = adaptive;
}

Window::Made Window::make() {
    if (fault("swapchain"))
        return Made::FAILED;
    VkSurfaceCapabilitiesKHR caps;
    if (!gpu_->ok(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu_->physical, gpu_->surface, &caps), "the surface"))
        return Made::FAILED;
    VkExtent2D size = caps.currentExtent;
    if (size.width == ~0u) {
        int w, h;
        this->size(w, h);
        size.width = std::clamp(uint32_t(w), caps.minImageExtent.width, caps.maxImageExtent.width);
        size.height = std::clamp(uint32_t(h), caps.minImageExtent.height, caps.maxImageExtent.height);
    }
    if (!size.width || !size.height)
        return Made::NOT_NOW;
    if (!(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT)) {
        gpu_->log("render: the window's pictures cannot be copied to");
        return Made::FAILED;
    }
    uint32_t n = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(gpu_->physical, gpu_->surface, &n, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(n);
    vkGetPhysicalDeviceSurfaceFormatsKHR(gpu_->physical, gpu_->surface, &n, formats.data());
    if (formats.empty())
        return Made::FAILED;
    VkSurfaceFormatKHR chosen = formats[0];
    for (auto &f : formats) // (the picture is as the PS2's bytes: no conversion wanted)
        if (f.format == VK_FORMAT_B8G8R8A8_UNORM || f.format == VK_FORMAT_R8G8B8A8_UNORM) {
            chosen = f;
            break;
        }
    vkGetPhysicalDeviceSurfacePresentModesKHR(gpu_->physical, gpu_->surface, &n, nullptr);
    std::vector<VkPresentModeKHR> modes(n);
    vkGetPhysicalDeviceSurfacePresentModesKHR(gpu_->physical, gpu_->surface, &n, modes.data());
    // Neither tears nor keeps anyone waiting: the newest picture at each refresh. (Pictures are made one a refresh.)
    VkPresentModeKHR want = vsync_ ? VK_PRESENT_MODE_MAILBOX_KHR : VK_PRESENT_MODE_IMMEDIATE_KHR;
    if (!vsync_ && std::find(modes.begin(), modes.end(), want) == modes.end())
        want = VK_PRESENT_MODE_MAILBOX_KHR;
    if (adaptive_)
        want = VK_PRESENT_MODE_FIFO_KHR;
    VkPresentModeKHR mode =
        std::find(modes.begin(), modes.end(), want) != modes.end() ? want : VK_PRESENT_MODE_FIFO_KHR;
    queues = mode == VK_PRESENT_MODE_FIFO_KHR;
    drop();
    VkSwapchainCreateInfoKHR info{};
    info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    info.surface = gpu_->surface;
    info.minImageCount = std::max(caps.minImageCount, 3u);
    if (caps.maxImageCount)
        info.minImageCount = std::min(info.minImageCount, caps.maxImageCount);
    info.imageFormat = format = chosen.format;
    info.imageColorSpace = chosen.colorSpace;
    info.imageExtent = size;
    info.imageArrayLayers = 1;
    attachable = caps.supportedUsageFlags & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    info.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | (attachable ? VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT : 0);
    info.preTransform = caps.currentTransform;
    info.compositeAlpha = caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
                              ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
                              : VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    info.presentMode = mode;
    info.clipped = VK_TRUE;
    info.oldSwapchain = chain_;
    VkSwapchainKHR made = VK_NULL_HANDLE;
    bool good = gpu_->ok(vkCreateSwapchainKHR(gpu_->device, &info, nullptr, &made), "vkCreateSwapchainKHR");
    if (chain_)
        vkDestroySwapchainKHR(gpu_->device, chain_, nullptr);
    chain_ = made;
    if (!good)
        return Made::FAILED;
    vkGetSwapchainImagesKHR(gpu_->device, chain_, &n, nullptr);
    images_.resize(n);
    vkGetSwapchainImagesKHR(gpu_->device, chain_, &n, images_.data());
    drawn_.resize(n);
    for (VkSemaphore &s : drawn_) {
        VkSemaphoreCreateInfo sem{};
        sem.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        gpu_->ok(vkCreateSemaphore(gpu_->device, &sem, nullptr, &s), "vkCreateSemaphore");
    }
    width = size.width;
    height = size.height;
    stale_ = false;
    return Made::YES;
}

bool Window::works() {
    int w, h;
    size(w, h);
    if (w <= 0 || h <= 0)
        return true;
    stale_ = true;
    made_for_w_ = w;
    made_for_h_ = h;
    return make() != Made::FAILED;
}

VkImage Window::acquire(VkSemaphore &ready, VkSemaphore &drawn) {
    int w, h;
    size(w, h);
    if (w <= 0 || h <= 0)
        return VK_NULL_HANDLE;
    constexpr uint64_t LONGEST = 100000000; // nanoseconds
    constexpr std::chrono::seconds LONG_ENOUGH{5};
    for (int attempt = 0; attempt < 2; attempt++) {
        if (attempt == 1 || stale_ || !chain_ || w != made_for_w_ || h != made_for_h_) {
            made_for_w_ = w;
            made_for_h_ = h;
            const Made made = make();
            if (made != Made::YES) {
                const auto now = std::chrono::steady_clock::now();
                if (made == Made::NOT_NOW || !failing_)
                    failing_since_ = now;
                failing_ = made == Made::FAILED;
                if (failing_ && now - failing_since_ >= LONG_ENOUGH) {
                    gpu_->log("render: the window has had no pictures for 5 seconds");
                    gpu_->lose(Gpu::Lost::WINDOW);
                }
                stale_ = true;
                return VK_NULL_HANDLE;
            }
            failing_ = false;
        }
        ready = ready_[gpu_->slot()];
        VkResult r = vkAcquireNextImageKHR(gpu_->device, chain_, LONGEST, ready, VK_NULL_HANDLE, &image_);
        if (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR) {
            stale_ = r == VK_SUBOPTIMAL_KHR;
            drawn = drawn_[image_];
            return images_[image_];
        }
        if (r == VK_TIMEOUT || r == VK_NOT_READY)
            return VK_NULL_HANDLE;
        if (r == VK_ERROR_SURFACE_LOST_KHR)
            gpu_->lose(Gpu::Lost::WINDOW);
        if (r != VK_ERROR_OUT_OF_DATE_KHR) {
            gpu_->ok(r, "vkAcquireNextImageKHR");
            return VK_NULL_HANDLE;
        }
    }
    return VK_NULL_HANDLE;
}

void Window::present() {
    VkPresentInfoKHR info{};
    info.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    info.waitSemaphoreCount = 1;
    info.pWaitSemaphores = &drawn_[image_];
    info.swapchainCount = 1;
    info.pSwapchains = &chain_;
    info.pImageIndices = &image_;
    VkResult r = vkQueuePresentKHR(gpu_->queue, &info);
    if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR)
        stale_ = true;
    else if (!gpu_->ok(r, "vkQueuePresentKHR") && r == VK_ERROR_SURFACE_LOST_KHR)
        gpu_->lose(Gpu::Lost::WINDOW);
}

} // namespace render
