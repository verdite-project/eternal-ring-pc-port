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

void Window::size(int &w, int &h) const {
    w = h = 0;
#ifdef RENDER_SDL
    if (sdl_)
        SDL_GetWindowSizeInPixels(static_cast<SDL_Window *>(sdl_), &w, &h);
#endif
}

void Window::attach(Gpu *gpu, void *sdl_window) {
    gpu_ = gpu;
    sdl_ = sdl_window;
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
    *this = Window();
}

void Window::set_vsync(bool on) {
    stale_ |= on != vsync_;
    vsync_ = on;
}

bool Window::make() {
    VkSurfaceCapabilitiesKHR caps;
    if (!gpu_->ok(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu_->physical, gpu_->surface, &caps), "the surface"))
        return false;
    VkExtent2D size = caps.currentExtent;
    if (size.width == ~0u) {
        int w, h;
        this->size(w, h);
        size.width = std::clamp(uint32_t(w), caps.minImageExtent.width, caps.maxImageExtent.width);
        size.height = std::clamp(uint32_t(h), caps.minImageExtent.height, caps.maxImageExtent.height);
    }
    if (!size.width || !size.height)
        return false;
    if (!(caps.supportedUsageFlags & VK_IMAGE_USAGE_TRANSFER_DST_BIT)) {
        gpu_->log("render: the window's pictures cannot be copied to");
        return false;
    }
    uint32_t n = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(gpu_->physical, gpu_->surface, &n, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(n);
    vkGetPhysicalDeviceSurfaceFormatsKHR(gpu_->physical, gpu_->surface, &n, formats.data());
    if (formats.empty())
        return false;
    VkSurfaceFormatKHR chosen = formats[0];
    for (auto &f : formats) // (the picture is as the PS2's bytes: no conversion wanted)
        if (f.format == VK_FORMAT_B8G8R8A8_UNORM || f.format == VK_FORMAT_R8G8B8A8_UNORM) {
            chosen = f;
            break;
        }
    vkGetPhysicalDeviceSurfacePresentModesKHR(gpu_->physical, gpu_->surface, &n, nullptr);
    std::vector<VkPresentModeKHR> modes(n);
    vkGetPhysicalDeviceSurfacePresentModesKHR(gpu_->physical, gpu_->surface, &n, modes.data());
    VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;
    if (!vsync_)
        for (VkPresentModeKHR want : {VK_PRESENT_MODE_IMMEDIATE_KHR, VK_PRESENT_MODE_MAILBOX_KHR})
            if (std::find(modes.begin(), modes.end(), want) != modes.end())
                mode = want;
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
        return false;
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
    return true;
}

VkImage Window::acquire(VkSemaphore &ready, VkSemaphore &drawn) {
    int w, h;
    size(w, h);
    if (w <= 0 || h <= 0)
        return VK_NULL_HANDLE;
    for (int attempt = 0; attempt < 2; attempt++) {
        if ((stale_ || uint32_t(w) != width || uint32_t(h) != height) && attempt == 0 && !make())
            return VK_NULL_HANDLE;
        if (attempt == 1 && !make())
            return VK_NULL_HANDLE;
        ready = ready_[gpu_->slot()];
        VkResult r = vkAcquireNextImageKHR(gpu_->device, chain_, UINT64_MAX, ready, VK_NULL_HANDLE, &image_);
        if (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR) {
            stale_ = r == VK_SUBOPTIMAL_KHR;
            drawn = drawn_[image_];
            return images_[image_];
        }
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
    else
        gpu_->ok(r, "vkQueuePresentKHR");
}

} // namespace render
