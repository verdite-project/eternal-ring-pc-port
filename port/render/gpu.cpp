#include "gpu.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace render {

namespace {
constexpr VkDeviceSize BLOCK = 32u << 20;
constexpr VkDeviceSize CHUNK = 8u << 20;

VkDeviceSize up(VkDeviceSize v, VkDeviceSize a) { return (v + a - 1) / a * a; }

bool has(const std::vector<VkExtensionProperties> &list, const char *name) {
    return std::any_of(list.begin(), list.end(), [&](auto &e) { return !strcmp(e.extensionName, name); });
}
} // namespace

VKAPI_ATTR VkBool32 VKAPI_CALL Gpu::on_message(VkDebugUtilsMessageSeverityFlagBitsEXT, VkDebugUtilsMessageTypeFlagsEXT,
                                               const VkDebugUtilsMessengerCallbackDataEXT *data, void *self) {
    Gpu *g = static_cast<Gpu *>(self);
    g->validation_messages++;
    g->log(std::string("render: validation: ") + (data->pMessage ? data->pMessage : "?"));
    return VK_FALSE;
}

bool Gpu::ok(VkResult r, const char *what) {
    if (r == VK_SUCCESS)
        return true;
    if (r == VK_ERROR_DEVICE_LOST || r == VK_ERROR_SURFACE_LOST_KHR) // (either way all is made anew)
        lost = true;
    log(std::string("render: ") + what + " failed (VkResult " + std::to_string(int(r)) + ")");
    return false;
}

bool Gpu::init(const GpuConfig &config) {
    config_ = config;
    if (volkInitialize() != VK_SUCCESS) {
        log("render: no Vulkan on this machine");
        return false;
    }
    if (volkGetInstanceVersion() < VK_API_VERSION_1_3) {
        log("render: Vulkan 1.3 is needed");
        return false;
    }

    uint32_t n = 0;
    vkEnumerateInstanceLayerProperties(&n, nullptr);
    std::vector<VkLayerProperties> layers(n);
    vkEnumerateInstanceLayerProperties(&n, layers.data());
    std::vector<const char *> use_layers, extensions = config.instance_extensions;
    const char *validation = "VK_LAYER_KHRONOS_validation";
    VkDebugUtilsMessengerCreateInfoEXT messenger{};
    messenger.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
    messenger.messageSeverity =
        VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
    messenger.messageType =
        VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
    messenger.pfnUserCallback = on_message;
    messenger.pUserData = this;
    VkValidationFeatureEnableEXT sync = VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT;
    VkValidationFeaturesEXT more{};
    more.sType = VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT;
    more.enabledValidationFeatureCount = 1;
    more.pEnabledValidationFeatures = &sync;
    more.pNext = &messenger;
    bool validating = false;
    if (config.validation) {
        validating =
            std::any_of(layers.begin(), layers.end(), [&](auto &l) { return !strcmp(l.layerName, validation); });
        if (validating) {
            use_layers.push_back(validation);
            extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
            extensions.push_back(VK_EXT_VALIDATION_FEATURES_EXTENSION_NAME);
        } else {
            log("render: validation asked for, but its layer is not installed");
        }
    }
    VkApplicationInfo app{};
    app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName = "Eternal Ring";
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    info.pNext = validating ? &more : nullptr;
    info.pApplicationInfo = &app;
    info.enabledLayerCount = uint32_t(use_layers.size());
    info.ppEnabledLayerNames = use_layers.data();
    info.enabledExtensionCount = uint32_t(extensions.size());
    info.ppEnabledExtensionNames = extensions.data();
    if (!ok(vkCreateInstance(&info, nullptr, &instance), "vkCreateInstance"))
        return false;
    volkLoadInstance(instance);
    if (validating)
        ok(vkCreateDebugUtilsMessengerEXT(instance, &messenger, nullptr, &messenger_), "the validation messenger");
    if (config.make_surface) {
        surface = config.make_surface(instance);
        if (!surface) {
            log("render: the window gave no Vulkan surface");
            return false;
        }
    }
    return pick_device() && make_device();
}

bool Gpu::pick_device() {
    uint32_t n = 0;
    vkEnumeratePhysicalDevices(instance, &n, nullptr);
    std::vector<VkPhysicalDevice> all(n);
    vkEnumeratePhysicalDevices(instance, &n, all.data());
    int best = -1;
    usable.clear();
    for (VkPhysicalDevice d : all) {
        VkPhysicalDeviceProperties p;
        vkGetPhysicalDeviceProperties(d, &p);
        std::string why;
        if (p.apiVersion < VK_API_VERSION_1_3) {
            why = "no Vulkan 1.3";
        } else {
            VkPhysicalDeviceVulkan13Features f13{};
            f13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
            VkPhysicalDeviceVulkan12Features f12{};
            f12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
            f12.pNext = &f13;
            VkPhysicalDeviceFeatures2 f{};
            f.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
            f.pNext = &f12;
            vkGetPhysicalDeviceFeatures2(d, &f);
            if (!f13.dynamicRendering || !f13.synchronization2 || !f13.shaderDemoteToHelperInvocation ||
                !f12.timelineSemaphore || !f12.bufferDeviceAddress || !f12.runtimeDescriptorArray ||
                !f12.descriptorBindingPartiallyBound || !f12.descriptorBindingSampledImageUpdateAfterBind ||
                !f.features.shaderSampledImageArrayDynamicIndexing || !f.features.shaderInt64)
                why = "it lacks a feature";
        }
        uint32_t families = 0, found = ~0u;
        vkGetPhysicalDeviceQueueFamilyProperties(d, &families, nullptr);
        std::vector<VkQueueFamilyProperties> q(families);
        vkGetPhysicalDeviceQueueFamilyProperties(d, &families, q.data());
        for (uint32_t i = 0; i < families && found == ~0u; i++) {
            VkBool32 shows = VK_TRUE;
            if (surface)
                vkGetPhysicalDeviceSurfaceSupportKHR(d, i, surface, &shows);
            if ((q[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && shows)
                found = i;
        }
        if (why.empty() && found == ~0u)
            why = "it cannot show to the window";
        if (!why.empty()) {
            log(std::string("render: not using ") + p.deviceName + ": " + why);
            continue;
        }
        if (std::find(usable.begin(), usable.end(), p.deviceName) == usable.end())
            usable.push_back(p.deviceName);
        int score = p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU     ? 3
                    : p.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2
                                                                             : 1;
        if (config_.gpu && *config_.gpu && strstr(p.deviceName, config_.gpu))
            score += strcmp(p.deviceName, config_.gpu) ? 10 : 20;
        if (score > best) {
            best = score;
            physical = d;
            properties = p;
            family = found;
        }
    }
    if (!physical) {
        log("render: no GPU here has what is needed");
        return false;
    }
    vkGetPhysicalDeviceMemoryProperties(physical, &memory_);
    log(std::string("render: ") + properties.deviceName);
    for (const std::string &other : usable)
        if (other != properties.deviceName)
            log("render: also here: " + other);
    return true;
}

bool Gpu::make_device() {
    VkPhysicalDeviceFeatures have;
    vkGetPhysicalDeviceFeatures(physical, &have);
    features = {};
    features.samplerAnisotropy = have.samplerAnisotropy;
    features.shaderSampledImageArrayDynamicIndexing = VK_TRUE;
    features.shaderInt64 = VK_TRUE;
    VkPhysicalDeviceVulkan13Features f13{};
    f13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
    f13.dynamicRendering = f13.synchronization2 = VK_TRUE;
    f13.shaderDemoteToHelperInvocation = VK_TRUE; // (glslang makes `discard` of it)
    VkPhysicalDeviceVulkan12Features f12{};
    f12.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES;
    f12.pNext = &f13;
    f12.timelineSemaphore = f12.bufferDeviceAddress = f12.runtimeDescriptorArray = VK_TRUE;
    f12.descriptorBindingPartiallyBound = f12.descriptorBindingSampledImageUpdateAfterBind = VK_TRUE;
    float priority = 1.0f;
    VkDeviceQueueCreateInfo q{};
    q.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    q.queueFamilyIndex = family;
    q.queueCount = 1;
    q.pQueuePriorities = &priority;
    uint32_t n = 0;
    vkEnumerateDeviceExtensionProperties(physical, nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> list(n);
    vkEnumerateDeviceExtensionProperties(physical, nullptr, &n, list.data());
    std::vector<const char *> extensions;
    if (surface) {
        if (!has(list, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) {
            log("render: this GPU cannot show to a window");
            return false;
        }
        extensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
    }
    VkDeviceCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    info.pNext = &f12;
    info.queueCreateInfoCount = 1;
    info.pQueueCreateInfos = &q;
    info.enabledExtensionCount = uint32_t(extensions.size());
    info.ppEnabledExtensionNames = extensions.data();
    info.pEnabledFeatures = &features;
    if (!ok(vkCreateDevice(physical, &info, nullptr, &device), "vkCreateDevice"))
        return false;
    volkLoadDevice(device);
    vkGetDeviceQueue(device, family, 0, &queue);

    VkSemaphoreTypeCreateInfo type{};
    type.sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO;
    type.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
    VkSemaphoreCreateInfo sem{};
    sem.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    sem.pNext = &type;
    if (!ok(vkCreateSemaphore(device, &sem, nullptr, &timeline_), "vkCreateSemaphore"))
        return false;
    uint32_t families = family + 1;
    std::vector<VkQueueFamilyProperties> of(families);
    vkGetPhysicalDeviceQueueFamilyProperties(physical, &families, of.data());
    const uint32_t bits = of[family].timestampValidBits;
    time_mask_ = bits >= 64 ? ~0ull : (1ull << bits) - 1;
    VkQueryPoolCreateInfo times{};
    times.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
    times.queryType = VK_QUERY_TYPE_TIMESTAMP;
    times.queryCount = SLOTS * TIMES;
    if (bits && !ok(vkCreateQueryPool(device, &times, nullptr, &times_), "vkCreateQueryPool"))
        times_ = VK_NULL_HANDLE; // (goes without)
    for (Slot &s : slots_) {
        VkCommandPoolCreateInfo pool{};
        pool.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        pool.queueFamilyIndex = family;
        if (!ok(vkCreateCommandPool(device, &pool, nullptr, &s.pool), "vkCreateCommandPool"))
            return false;
        VkCommandBufferAllocateInfo cb{};
        cb.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        cb.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cb.commandBufferCount = 1;
        cb.commandPool = s.pool;
        if (!ok(vkAllocateCommandBuffers(device, &cb, &s.cmd), "vkAllocateCommandBuffers"))
            return false;
    }
    return true;
}

void Gpu::shutdown() {
    if (device) {
        vkDeviceWaitIdle(device);
        for (Slot &s : slots_) {
            for (Buffer &b : s.chunks)
                release(b);
            s.chunks.clear();
        }
        collect(~0ull);
        for (Slot &s : slots_)
            if (s.pool)
                vkDestroyCommandPool(device, s.pool, nullptr);
        if (timeline_)
            vkDestroySemaphore(device, timeline_, nullptr);
        if (times_)
            vkDestroyQueryPool(device, times_, nullptr);
        for (Pool &p : pools_)
            for (Block &b : p.blocks)
                if (b.memory)
                    vkFreeMemory(device, b.memory, nullptr);
        vkDestroyDevice(device, nullptr);
    }
    if (instance) {
        if (surface)
            vkDestroySurfaceKHR(instance, surface, nullptr);
        if (messenger_)
            vkDestroyDebugUtilsMessengerEXT(instance, messenger_, nullptr);
        vkDestroyInstance(instance, nullptr);
    }
}

bool Gpu::allocate(const VkMemoryRequirements &need, VkMemoryPropertyFlags want, VkMemoryPropertyFlags like, bool image,
                   Allocation &out) {
    std::lock_guard<std::mutex> hold(mutex_);
    for (VkMemoryPropertyFlags flags : {want | like, want}) {
        for (uint32_t type = 0; type < memory_.memoryTypeCount; type++) {
            if (!(need.memoryTypeBits >> type & 1) || (memory_.memoryTypes[type].propertyFlags & flags) != flags)
                continue;
            bool mapped = want & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;
            uint32_t pool = 0;
            while (pool < pools_.size() &&
                   (pools_[pool].type != type || pools_[pool].image != image || pools_[pool].mapped != mapped))
                pool++;
            if (pool == pools_.size())
                pools_.push_back({type, image, mapped, {}});
            Pool &p = pools_[pool];
            for (int attempt = 0; attempt < 2; attempt++) {
                for (uint32_t b = 0; b < p.blocks.size(); b++) {
                    auto &free = p.blocks[b].free;
                    for (size_t i = 0; i < free.size(); i++) {
                        VkDeviceSize at = up(free[i].offset, need.alignment), end = free[i].offset + free[i].size;
                        if (at + need.size > end)
                            continue;
                        Range before{free[i].offset, at - free[i].offset}, after{at + need.size, end - at - need.size};
                        free.erase(free.begin() + i);
                        if (after.size)
                            free.insert(free.begin() + i, after);
                        if (before.size)
                            free.insert(free.begin() + i, before);
                        out = {pool, b, p.blocks[b].memory, at, need.size, mapped ? p.blocks[b].mapped + at : nullptr};
                        return true;
                    }
                }
                if (attempt)
                    break;
                VkMemoryAllocateFlagsInfo address{};
                address.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO;
                address.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
                VkMemoryAllocateInfo info{};
                info.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
                info.pNext = image ? nullptr : &address;
                info.allocationSize = std::max(BLOCK, need.size);
                info.memoryTypeIndex = type;
                Block b{};
                b.size = info.allocationSize;
                if (vkAllocateMemory(device, &info, nullptr, &b.memory) != VK_SUCCESS)
                    break; // (this type is full: try the next)
                if (mapped && vkMapMemory(device, b.memory, 0, VK_WHOLE_SIZE, 0,
                                          reinterpret_cast<void **>(&b.mapped)) != VK_SUCCESS) {
                    vkFreeMemory(device, b.memory, nullptr);
                    break;
                }
                b.free.push_back({0, b.size});
                allocated += b.size;
                auto gone = std::find_if(p.blocks.begin(), p.blocks.end(), [](const Block &x) { return !x.memory; });
                if (gone != p.blocks.end())
                    *gone = std::move(b);
                else
                    p.blocks.push_back(std::move(b));
            }
        }
        if (!like)
            break;
    }
    log("render: out of GPU memory");
    return false;
}

void Gpu::free(const Allocation &a) {
    if (a.pool == ~0u)
        return;
    std::lock_guard<std::mutex> hold(mutex_);
    Block &b = pools_[a.pool].blocks[a.block];
    auto &f = b.free;
    size_t i = 0;
    while (i < f.size() && f[i].offset < a.offset)
        i++;
    f.insert(f.begin() + i, {a.offset, a.size});
    if (i + 1 < f.size() && f[i].offset + f[i].size == f[i + 1].offset) {
        f[i].size += f[i + 1].size;
        f.erase(f.begin() + i + 1);
    }
    if (i && f[i - 1].offset + f[i - 1].size == f[i].offset) {
        f[i - 1].size += f[i].size;
        f.erase(f.begin() + i);
    }
    if (f.size() == 1 && f[0].size == b.size && b.size > BLOCK) { // made for one big thing: given back
        vkFreeMemory(device, b.memory, nullptr);
        allocated -= b.size;
        b = {};
    }
}

Buffer Gpu::make_buffer(VkDeviceSize size, VkBufferUsageFlags usage, bool host, bool read_back) {
    Buffer b;
    b.size = size;
    VkBufferCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    info.size = size;
    info.usage = usage;
    if (!ok(vkCreateBuffer(device, &info, nullptr, &b.buffer), "vkCreateBuffer"))
        return {};
    VkMemoryRequirements need;
    vkGetBufferMemoryRequirements(device, b.buffer, &need);
    VkMemoryPropertyFlags want = host ? VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT
                                      : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    VkMemoryPropertyFlags like = read_back ? VK_MEMORY_PROPERTY_HOST_CACHED_BIT
                                 : host    ? VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT
                                           : 0;
    if (!allocate(need, want, like, false, b.memory) ||
        !ok(vkBindBufferMemory(device, b.buffer, b.memory.memory, b.memory.offset), "vkBindBufferMemory")) {
        vkDestroyBuffer(device, b.buffer, nullptr);
        return {};
    }
    if (usage & VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT) {
        VkBufferDeviceAddressInfo a{};
        a.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO;
        a.buffer = b.buffer;
        b.address = vkGetBufferDeviceAddress(device, &a);
    }
    return b;
}

Image Gpu::make_image(VkFormat format, uint32_t w, uint32_t h, VkImageUsageFlags usage, uint32_t layers,
                      uint32_t levels, VkSampleCountFlagBits samples) {
    Image i;
    i.format = format;
    i.width = w;
    i.height = h;
    i.layers = layers;
    i.levels = levels;
    VkImageCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    info.imageType = VK_IMAGE_TYPE_2D;
    info.format = format;
    info.extent = {w, h, 1};
    info.mipLevels = levels;
    info.arrayLayers = layers;
    info.samples = samples;
    info.usage = usage;
    if (!ok(vkCreateImage(device, &info, nullptr, &i.image), "vkCreateImage"))
        return {};
    VkMemoryRequirements need;
    vkGetImageMemoryRequirements(device, i.image, &need);
    if (!allocate(need, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, 0, true, i.memory) ||
        !ok(vkBindImageMemory(device, i.image, i.memory.memory, i.memory.offset), "vkBindImageMemory")) {
        vkDestroyImage(device, i.image, nullptr);
        return {};
    }
    VkImageViewCreateInfo view{};
    view.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    view.image = i.image;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    view.format = format;
    view.subresourceRange = {
        VkImageAspectFlags(format == VK_FORMAT_D32_SFLOAT ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT), 0,
        levels, 0, layers};
    ok(vkCreateImageView(device, &view, nullptr, &i.view), "vkCreateImageView");
    return i;
}

void Gpu::later(std::function<void()> f) {
    std::lock_guard<std::mutex> hold(mutex_);
    later_.push_back({serial_, std::move(f)});
}

void Gpu::release(Buffer &b) {
    if (b.buffer)
        later([this, b] {
            vkDestroyBuffer(device, b.buffer, nullptr);
            free(b.memory);
        });
    b = {};
}

void Gpu::release(Image &i) {
    if (i.image)
        later([this, i] {
            vkDestroyImageView(device, i.view, nullptr);
            vkDestroyImage(device, i.image, nullptr);
            free(i.memory);
        });
    i = {};
}

void Gpu::collect(uint64_t done) {
    for (;;) {
        std::function<void()> f; // (outside the lock: it frees memory, and may ask for more to be done later)
        {
            std::lock_guard<std::mutex> hold(mutex_);
            if (later_.empty() || later_.front().serial > done)
                return;
            f = std::move(later_.front().f);
            later_.pop_front();
        }
        f();
    }
}

VkCommandBuffer Gpu::begin() {
    Slot &s = slots_[slot_];
    VkSemaphoreWaitInfo wait{};
    wait.sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO;
    wait.semaphoreCount = 1;
    wait.pSemaphores = &timeline_;
    wait.pValues = &s.serial;
    if (lost)
        vkDeviceWaitIdle(device); // (one that ran out of memory may still be at work)
    else
        ok(vkWaitSemaphores(device, &wait, UINT64_MAX), "waiting for the GPU");
    s.spare.clear();
    uint64_t done = 0;
    vkGetSemaphoreCounterValue(device, timeline_, &done);
    collect(done);
    vkResetCommandPool(device, s.pool, 0);
    s.chunk = 0;
    s.used = 0;
    VkCommandBufferBeginInfo info{};
    info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    ok(vkBeginCommandBuffer(s.cmd, &info), "vkBeginCommandBuffer");
    if (times_) {
        uint64_t at[TIMES];
        const uint32_t n = s.times & ~1u; // (one that began and did not end is none)
        if (n && !lost && vkGetQueryPoolResults(device, times_, slot_ * TIMES, n, n * 8, at, 8, VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
            auto seconds = [&](uint32_t from) {
                return double((at[from + 1] - at[from]) & time_mask_) * double(properties.limits.timestampPeriod) * 1e-9;
            };
            const double shader = n == 4 ? seconds(2) : 0;
            shader_seconds = shader;
            picture_seconds = seconds(0) + shader;
            pictures_timed++;
        }
        s.times = 0;
        vkCmdResetQueryPool(s.cmd, times_, slot_ * TIMES, TIMES);
        // (all commands: not before the picture under way is done)
        time_now(0);
    }
    return s.cmd;
}

void Gpu::time_now(uint32_t which) {
    Slot &s = slots_[slot_];
    if (!times_ || s.times != which)
        return;
    vkCmdWriteTimestamp2(s.cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, times_, slot_ * TIMES + which);
    s.times++;
}

void Gpu::picture_drawn() { time_now(1); }
void Gpu::screen_shader(bool done) { time_now(done ? 3 : 2); }

const char *fault(const char *kind) {
    const char *asked = getenv("ER_RENDER_FAULT");
    const size_t n = strlen(kind);
    return !asked || strncmp(asked, kind, n) ? nullptr : asked[n] == ':' ? asked + n + 1 : asked[n] ? nullptr : asked + n;
}

Span Gpu::span(VkDeviceSize size, VkDeviceSize align) {
    Slot &s = slots_[slot_];
    static int until_fault = fault("memory") ? atoi(fault("memory")) : -1;
    if (until_fault >= 0 && until_fault-- == 0) {
        log("render: a memory fault as asked for");
        lose(Lost::MEMORY);
    }
    while (!lost) {
        if (s.chunk < s.chunks.size()) {
            Buffer &c = s.chunks[s.chunk];
            VkDeviceSize at = up(s.used, align);
            if (at + size <= c.size) {
                s.used = at + size;
                return {c.buffer, at, c.address + at, c.memory.mapped + at};
            }
            s.chunk++;
            s.used = 0;
            continue;
        }
        s.chunks.push_back(make_buffer(std::max(CHUNK, size),
                                       VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT |
                                           VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                                       true));
        if (!s.chunks.back().buffer) {
            log("render: no memory for a frame's data");
            s.chunks.pop_back();
            lose(Lost::MEMORY);
        }
    }
    s.spare.emplace_back(size_t(size) + 16);
    uint8_t *data = s.spare.back().data();
    return {VK_NULL_HANDLE, 0, 0, data + (16 - (reinterpret_cast<uintptr_t>(data) & 15))};
}

void Gpu::submit(VkSemaphore wait, VkSemaphore signal) {
    Slot &s = slots_[slot_];
    ok(vkEndCommandBuffer(s.cmd), "vkEndCommandBuffer");
    {
        std::lock_guard<std::mutex> hold(mutex_);
        s.serial = serial_++;
    }
    VkSemaphoreSubmitInfo w{};
    w.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    w.semaphore = wait;
    w.stageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    VkSemaphoreSubmitInfo done[2]{};
    done[0].sType = done[1].sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    done[0].semaphore = timeline_;
    done[0].value = s.serial;
    done[0].stageMask = done[1].stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    done[1].semaphore = signal;
    VkCommandBufferSubmitInfo cb{};
    cb.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
    cb.commandBuffer = s.cmd;
    VkSubmitInfo2 info{};
    info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
    info.waitSemaphoreInfoCount = wait ? 1 : 0;
    info.pWaitSemaphoreInfos = &w;
    info.commandBufferInfoCount = 1;
    info.pCommandBufferInfos = &cb;
    info.signalSemaphoreInfoCount = signal ? 2 : 1;
    info.pSignalSemaphoreInfos = done;
    if (!lost && !ok(vkQueueSubmit2(queue, 1, &info, VK_NULL_HANDLE), "vkQueueSubmit2"))
        lose(Lost::DEVICE); // (whatever the reason: its serial never comes, and the next to wait for it would wait for ever)
    slot_ = (slot_ + 1) % SLOTS;
}

void Gpu::wait_idle() {
    if (device)
        ok(vkDeviceWaitIdle(device), "vkDeviceWaitIdle");
}

void Gpu::barrier(VkImage image, VkImageLayout from, VkImageLayout to, VkPipelineStageFlags2 src_stage,
                  VkAccessFlags2 src, VkPipelineStageFlags2 dst_stage, VkAccessFlags2 dst, VkImageAspectFlags aspect) {
    VkImageMemoryBarrier2 b{};
    b.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    b.srcStageMask = src_stage;
    b.srcAccessMask = src;
    b.dstStageMask = dst_stage;
    b.dstAccessMask = dst;
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image;
    b.subresourceRange = {aspect, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS};
    VkDependencyInfo d{};
    d.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    d.imageMemoryBarrierCount = 1;
    d.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(slots_[slot_].cmd, &d);
}

} // namespace render
