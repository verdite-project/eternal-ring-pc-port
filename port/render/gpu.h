// Vulkan 1.3: the device, memory, and work handed to it in order. One queue; one thread at a time makes and submits work,
// while others may make and release buffers and images.
#pragma once

#include "volk.h"

#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace render {

struct Allocation {
    uint32_t pool = ~0u, block = 0;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkDeviceSize offset = 0, size = 0;
    uint8_t *mapped = nullptr;
};

struct Buffer {
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceSize size = 0;
    VkDeviceAddress address = 0;
    Allocation memory;
};

struct Image {
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkFormat format = VK_FORMAT_UNDEFINED;
    uint32_t width = 0, height = 0, layers = 1, levels = 1;
    Allocation memory;
};

// Host memory written by the CPU for one submission.
struct Span {
    VkBuffer buffer;
    VkDeviceSize offset;
    VkDeviceAddress address;
    uint8_t *data;
};

struct GpuConfig {
    bool validation = false;
    const char *gpu = nullptr;
    std::vector<const char *> instance_extensions; // the window's
    // Makes the window's surface; null when headless.
    std::function<VkSurfaceKHR(VkInstance)> make_surface;
    std::function<void(const std::string &)> log;
};

// Developers: ER_RENDER_FAULT=KIND[:WITH]. That kind of call fails without the driver being asked. Null: another kind or none.
const char *fault(const char *kind);

class Gpu {
public:
    static constexpr uint32_t SLOTS = 2;
    static constexpr uint32_t TIMES = 4; // timestamps in each

    bool init(const GpuConfig &config);
    void shutdown();

    Buffer make_buffer(VkDeviceSize size, VkBufferUsageFlags usage, bool host, bool read_back = false);
    Image make_image(VkFormat format, uint32_t w, uint32_t h, VkImageUsageFlags usage, uint32_t layers = 1,
                     uint32_t levels = 1, VkSampleCountFlagBits samples = VK_SAMPLE_COUNT_1_BIT);
    // Freed once the work that may use them is done: this submission's, if one is being made.
    void release(Buffer &b);
    void release(Image &i);
    void later(std::function<void()> f);

    // One submission at a time: begin waits for the slot's last work.
    VkCommandBuffer begin();
    // Without memory: `lost`, memory of the program's own (no buffer), and what is recorded is never submitted.
    Span span(VkDeviceSize size, VkDeviceSize align = 16);
    // `wait` and `signal` are a swapchain's semaphores, or null.
    void submit(VkSemaphore wait = VK_NULL_HANDLE, VkSemaphore signal = VK_NULL_HANDLE);
    void wait_idle();
    // The GPU's own time for the last picture done, `picture_seconds`: from begin() to picture_drawn(), and what is between
    // the two calls of screen_shader(), `shader_seconds` of it. (Not what is between those: there the window is waited for.)
    void picture_drawn();
    void screen_shader(bool done);
    std::atomic<double> picture_seconds{0}; // 0: none yet, or this GPU cannot say
    std::atomic<double> shader_seconds{0};
    std::atomic<uint32_t> pictures_timed{0};
    uint32_t slot() const { return slot_; }

    void barrier(VkImage image, VkImageLayout from, VkImageLayout to, VkPipelineStageFlags2 src_stage,
                 VkAccessFlags2 src, VkPipelineStageFlags2 dst_stage, VkAccessFlags2 dst,
                 VkImageAspectFlags aspect = VK_IMAGE_ASPECT_COLOR_BIT);
    bool ok(VkResult r, const char *what);
    void log(const std::string &s) const { config_.log(s); }

    VkInstance instance = VK_NULL_HANDLE;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkPhysicalDevice physical = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties properties{};
    VkPhysicalDeviceFeatures features{};
    VkDevice device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t family = 0;
    std::atomic<uint32_t> validation_messages{0};
    std::atomic<uint64_t> allocated{0};
    std::atomic<bool> lost{false};
    enum class Lost { DEVICE, MEMORY, WINDOW };
    std::atomic<Lost> lost_to{Lost::DEVICE};
    void lose(Lost to) {
        if (!lost)
            lost_to = to;
        lost = true;
    }
    std::vector<std::string> usable; // the names of the GPUs that have what is needed

private:
    struct Range {
        VkDeviceSize offset, size;
    };
    struct Block {
        VkDeviceMemory memory;
        VkDeviceSize size;
        uint8_t *mapped;
        std::vector<Range> free; // in order of offset
    };
    struct Pool { // one kind of memory; images and buffers apart, so that bufferImageGranularity never matters
        uint32_t type;
        bool image, mapped;
        std::vector<Block> blocks;
    };
    struct Slot {
        VkCommandPool pool = VK_NULL_HANDLE;
        VkCommandBuffer cmd = VK_NULL_HANDLE;
        uint64_t serial = 0;
        uint32_t times = 0; // how many of its timestamps are written: 1, 2, or with a screen shader 4
        std::vector<Buffer> chunks;
        size_t chunk = 0;
        VkDeviceSize used = 0;
        std::vector<std::vector<uint8_t>> spare;
    };
    struct Later {
        uint64_t serial;
        std::function<void()> f;
    };

    bool pick_device();
    bool make_device();
    bool allocate(const VkMemoryRequirements &need, VkMemoryPropertyFlags want, VkMemoryPropertyFlags like, bool image,
                  Allocation &out);
    void free(const Allocation &a);
    void collect(uint64_t done);
    static VKAPI_ATTR VkBool32 VKAPI_CALL on_message(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                                     VkDebugUtilsMessageTypeFlagsEXT type,
                                                     const VkDebugUtilsMessengerCallbackDataEXT *data, void *self);

    GpuConfig config_;
    VkDebugUtilsMessengerEXT messenger_ = VK_NULL_HANDLE;
    VkPhysicalDeviceMemoryProperties memory_{};
    std::mutex mutex_; // pools_, serial_, later_
    std::vector<Pool> pools_;
    void time_now(uint32_t which);
    Slot slots_[SLOTS];
    uint32_t slot_ = 0;
    uint64_t serial_ = 1; // of the submission being recorded, or the next
    VkSemaphore timeline_ = VK_NULL_HANDLE;
    VkQueryPool times_ = VK_NULL_HANDLE; // two for each slot
    uint64_t time_mask_ = 0;
    std::deque<Later> later_;
};

} // namespace render
