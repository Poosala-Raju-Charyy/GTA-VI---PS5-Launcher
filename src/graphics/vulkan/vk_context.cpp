#include "graphics/vulkan/vk_context.h"

#include <algorithm>
#include <cstring>
#include <iostream>
#include <stdexcept>

namespace ps5::gfx {

namespace {

void check_vk(VkResult result, const char* expr) {
    if (result != VK_SUCCESS) {
        throw std::runtime_error(std::string("Vulkan call failed (") + expr +
                                 "), VkResult=" + std::to_string(static_cast<int>(result)));
    }
}

VKAPI_ATTR VkBool32 VKAPI_CALL debug_callback(
    VkDebugUtilsMessageSeverityFlagBitsEXT severity,
    VkDebugUtilsMessageTypeFlagsEXT /*type*/,
    const VkDebugUtilsMessengerCallbackDataEXT* callback_data,
    void* /*user_data*/) {
    if (severity >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT) {
        std::cerr << "[Vulkan Validation] " << (callback_data ? callback_data->pMessage : "") << "\n";
    }
    return VK_FALSE;
}

bool has_layer(const char* name) {
    uint32_t count = 0;
    vkEnumerateInstanceLayerProperties(&count, nullptr);
    std::vector<VkLayerProperties> layers(count);
    vkEnumerateInstanceLayerProperties(&count, layers.data());
    for (const auto& layer : layers) {
        if (std::strcmp(layer.layerName, name) == 0) {
            return true;
        }
    }
    return false;
}

bool has_device_extension(VkPhysicalDevice phys, const char* ext_name) {
    uint32_t count = 0;
    vkEnumerateDeviceExtensionProperties(phys, nullptr, &count, nullptr);
    std::vector<VkExtensionProperties> exts(count);
    vkEnumerateDeviceExtensionProperties(phys, nullptr, &count, exts.data());
    for (const auto& ext : exts) {
        if (std::strcmp(ext.extensionName, ext_name) == 0) {
            return true;
        }
    }
    return false;
}

} // namespace

VkContext::~VkContext() {
    shutdown();
}

void VkContext::initialize(HINSTANCE hinstance, HWND hwnd, const VkContextConfig& config) {
    if (initialized_) {
        return;
    }
    if (!hwnd) {
        throw std::invalid_argument("VkContext::initialize requires a valid HWND");
    }

    frames_in_flight_ = std::max<uint32_t>(1, config.frames_in_flight);
    vsync_ = config.vsync;

    create_instance(config);
    if (config.enable_validation) {
        setup_debug_messenger();
    }
    create_surface(hinstance, hwnd);
    pick_physical_device();
    create_logical_device(config);
    create_swapchain(config.width, config.height, vsync_);
    create_swapchain_image_views();
    create_frame_sync_objects(frames_in_flight_);

    initialized_ = true;
}

void VkContext::shutdown() {
    if (!initialized_ && instance_ == VK_NULL_HANDLE) {
        return;
    }

    if (device_ != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(device_);
        destroy_frame_sync_objects();
        destroy_swapchain();
        vkDestroyDevice(device_, nullptr);
        device_ = VK_NULL_HANDLE;
    }

    if (surface_ != VK_NULL_HANDLE && instance_ != VK_NULL_HANDLE) {
        vkDestroySurfaceKHR(instance_, surface_, nullptr);
        surface_ = VK_NULL_HANDLE;
    }

    if (debug_messenger_ != VK_NULL_HANDLE && instance_ != VK_NULL_HANDLE) {
        auto destroy_fn = reinterpret_cast<PFN_vkDestroyDebugUtilsMessengerEXT>(
            vkGetInstanceProcAddr(instance_, "vkDestroyDebugUtilsMessengerEXT"));
        if (destroy_fn) {
            destroy_fn(instance_, debug_messenger_, nullptr);
        }
        debug_messenger_ = VK_NULL_HANDLE;
    }

    if (instance_ != VK_NULL_HANDLE) {
        vkDestroyInstance(instance_, nullptr);
        instance_ = VK_NULL_HANDLE;
    }

    initialized_ = false;
}

void VkContext::wait_idle() const {
    if (device_ != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(device_);
    }
}

void VkContext::recreate_swapchain(uint32_t width, uint32_t height) {
    if (width == 0 || height == 0) {
        return;
    }
    vkDeviceWaitIdle(device_);
    destroy_swapchain();
    create_swapchain(width, height, vsync_);
    create_swapchain_image_views();
}

void VkContext::create_instance(const VkContextConfig& config) {
    VkApplicationInfo app_info{};
    app_info.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app_info.pApplicationName = config.app_name.c_str();
    app_info.applicationVersion = config.app_version;
    app_info.pEngineName = "ps5_launcher_vk";
    app_info.engineVersion = VK_MAKE_VERSION(0, 1, 0);
    app_info.apiVersion = VK_API_VERSION_1_3;

    std::vector<const char*> extensions = {
        VK_KHR_SURFACE_EXTENSION_NAME,
        VK_KHR_WIN32_SURFACE_EXTENSION_NAME,
    };

    std::vector<const char*> layers;
    const char* validation_layer = "VK_LAYER_KHRONOS_validation";
    if (config.enable_validation && has_layer(validation_layer)) {
        layers.push_back(validation_layer);
        extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    }

    VkInstanceCreateInfo create_info{};
    create_info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    create_info.pApplicationInfo = &app_info;
    create_info.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
    create_info.ppEnabledExtensionNames = extensions.data();
    create_info.enabledLayerCount = static_cast<uint32_t>(layers.size());
    create_info.ppEnabledLayerNames = layers.data();

    check_vk(vkCreateInstance(&create_info, nullptr, &instance_), "vkCreateInstance");
}

void VkContext::setup_debug_messenger() {
    auto create_fn = reinterpret_cast<PFN_vkCreateDebugUtilsMessengerEXT>(
        vkGetInstanceProcAddr(instance_, "vkCreateDebugUtilsMessengerEXT"));
    if (!create_fn) {
        return;
    }

    VkDebugUtilsMessengerCreateInfoEXT info{};
    info.sType = VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT;
    info.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT |
                           VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
    info.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT |
                       VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                       VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
    info.pfnUserCallback = debug_callback;

    create_fn(instance_, &info, nullptr, &debug_messenger_);
}

void VkContext::create_surface(HINSTANCE hinstance, HWND hwnd) {
    VkWin32SurfaceCreateInfoKHR surface_info{};
    surface_info.sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR;
    surface_info.hinstance = hinstance ? hinstance : GetModuleHandleW(nullptr);
    surface_info.hwnd = hwnd;

    check_vk(vkCreateWin32SurfaceKHR(instance_, &surface_info, nullptr, &surface_),
             "vkCreateWin32SurfaceKHR");
}

void VkContext::pick_physical_device() {
    uint32_t count = 0;
    vkEnumeratePhysicalDevices(instance_, &count, nullptr);
    if (count == 0) {
        throw std::runtime_error("No Vulkan-capable GPU found on Windows 10");
    }

    std::vector<VkPhysicalDevice> devices(count);
    vkEnumeratePhysicalDevices(instance_, &count, devices.data());

    for (VkPhysicalDevice dev : devices) {
        if (!has_device_extension(dev, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) {
            continue;
        }

        uint32_t q_count = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(dev, &q_count, nullptr);
        std::vector<VkQueueFamilyProperties> q_props(q_count);
        vkGetPhysicalDeviceQueueFamilyProperties(dev, &q_count, q_props.data());

        for (uint32_t i = 0; i < q_count; ++i) {
            VkBool32 present_ok = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(dev, i, surface_, &present_ok);
            if ((q_props[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present_ok == VK_TRUE) {
                physical_device_ = dev;
                graphics_family_index_ = i;
                return;
            }
        }
    }

    throw std::runtime_error("No suitable Vulkan physical device with graphics + present support");
}

void VkContext::create_logical_device(const VkContextConfig& /*config*/) {
    float queue_priority = 1.0f;
    VkDeviceQueueCreateInfo queue_info{};
    queue_info.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queue_info.queueFamilyIndex = graphics_family_index_;
    queue_info.queueCount = 1;
    queue_info.pQueuePriorities = &queue_priority;

    VkPhysicalDeviceSynchronization2Features sync2{};
    sync2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SYNCHRONIZATION_2_FEATURES;
    sync2.synchronization2 = VK_TRUE;

    VkPhysicalDeviceDynamicRenderingFeatures dyn_rendering{};
    dyn_rendering.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DYNAMIC_RENDERING_FEATURES;
    dyn_rendering.dynamicRendering = VK_TRUE;
    dyn_rendering.pNext = &sync2;

    VkPhysicalDeviceFeatures2 features2{};
    features2.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    features2.pNext = &dyn_rendering;

    std::vector<const char*> dev_exts = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};

    VkDeviceCreateInfo dev_info{};
    dev_info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    dev_info.pNext = &features2;
    dev_info.queueCreateInfoCount = 1;
    dev_info.pQueueCreateInfos = &queue_info;
    dev_info.enabledExtensionCount = static_cast<uint32_t>(dev_exts.size());
    dev_info.ppEnabledExtensionNames = dev_exts.data();

    check_vk(vkCreateDevice(physical_device_, &dev_info, nullptr, &device_), "vkCreateDevice");
    vkGetDeviceQueue(device_, graphics_family_index_, 0, &graphics_queue_);
}

void VkContext::create_swapchain(uint32_t width, uint32_t height, bool vsync) {
    VkSurfaceCapabilitiesKHR caps{};
    check_vk(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physical_device_, surface_, &caps),
             "vkGetPhysicalDeviceSurfaceCapabilitiesKHR");

    uint32_t fmt_count = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(physical_device_, surface_, &fmt_count, nullptr);
    std::vector<VkSurfaceFormatKHR> formats(fmt_count);
    vkGetPhysicalDeviceSurfaceFormatsKHR(physical_device_, surface_, &fmt_count, formats.data());

    VkSurfaceFormatKHR chosen_fmt = formats[0];
    for (const auto& f : formats) {
        if (f.format == VK_FORMAT_B8G8R8A8_UNORM && f.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
            chosen_fmt = f;
            break;
        }
    }
    swapchain_format_ = chosen_fmt.format;
    swapchain_color_space_ = chosen_fmt.colorSpace;

    uint32_t mode_count = 0;
    vkGetPhysicalDeviceSurfacePresentModesKHR(physical_device_, surface_, &mode_count, nullptr);
    std::vector<VkPresentModeKHR> modes(mode_count);
    vkGetPhysicalDeviceSurfacePresentModesKHR(physical_device_, surface_, &mode_count, modes.data());

    VkPresentModeKHR present_mode = VK_PRESENT_MODE_FIFO_KHR;
    if (!vsync) {
        for (VkPresentModeKHR m : modes) {
            if (m == VK_PRESENT_MODE_MAILBOX_KHR) {
                present_mode = m;
                break;
            }
            if (m == VK_PRESENT_MODE_IMMEDIATE_KHR) {
                present_mode = m;
            }
        }
    }

    if (caps.currentExtent.width != UINT32_MAX) {
        swapchain_extent_ = caps.currentExtent;
    } else {
        swapchain_extent_.width = std::clamp(width, caps.minImageExtent.width, caps.maxImageExtent.width);
        swapchain_extent_.height = std::clamp(height, caps.minImageExtent.height, caps.maxImageExtent.height);
    }

    uint32_t image_count = caps.minImageCount + 1;
    if (caps.maxImageCount > 0 && image_count > caps.maxImageCount) {
        image_count = caps.maxImageCount;
    }

    VkSwapchainCreateInfoKHR sc_info{};
    sc_info.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    sc_info.surface = surface_;
    sc_info.minImageCount = image_count;
    sc_info.imageFormat = swapchain_format_;
    sc_info.imageColorSpace = swapchain_color_space_;
    sc_info.imageExtent = swapchain_extent_;
    sc_info.imageArrayLayers = 1;
    sc_info.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    sc_info.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    sc_info.preTransform = caps.currentTransform;
    sc_info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    sc_info.presentMode = present_mode;
    sc_info.clipped = VK_TRUE;

    check_vk(vkCreateSwapchainKHR(device_, &sc_info, nullptr, &swapchain_), "vkCreateSwapchainKHR");

    uint32_t actual_images = 0;
    vkGetSwapchainImagesKHR(device_, swapchain_, &actual_images, nullptr);
    swapchain_images_.resize(actual_images);
    vkGetSwapchainImagesKHR(device_, swapchain_, &actual_images, swapchain_images_.data());
}

void VkContext::create_swapchain_image_views() {
    destroy_swapchain();
    uint32_t actual_images = 0;
    vkGetSwapchainImagesKHR(device_, swapchain_, &actual_images, nullptr);
    swapchain_images_.resize(actual_images);
    vkGetSwapchainImagesKHR(device_, swapchain_, &actual_images, swapchain_images_.data());

    swapchain_image_views_.resize(swapchain_images_.size(), VK_NULL_HANDLE);
    for (size_t i = 0; i < swapchain_images_.size(); ++i) {
        VkImageViewCreateInfo view_info{};
        view_info.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        view_info.image = swapchain_images_[i];
        view_info.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view_info.format = swapchain_format_;
        view_info.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        view_info.subresourceRange.baseMipLevel = 0;
        view_info.subresourceRange.levelCount = 1;
        view_info.subresourceRange.baseArrayLayer = 0;
        view_info.subresourceRange.layerCount = 1;

        check_vk(vkCreateImageView(device_, &view_info, nullptr, &swapchain_image_views_[i]),
                 "vkCreateImageView");
    }
}

void VkContext::destroy_swapchain() {
    for (VkImageView view : swapchain_image_views_) {
        if (view != VK_NULL_HANDLE && device_ != VK_NULL_HANDLE) {
            vkDestroyImageView(device_, view, nullptr);
        }
    }
    swapchain_image_views_.clear();
    swapchain_images_.clear();

    if (swapchain_ != VK_NULL_HANDLE && device_ != VK_NULL_HANDLE) {
        vkDestroySwapchainKHR(device_, swapchain_, nullptr);
        swapchain_ = VK_NULL_HANDLE;
    }
}

void VkContext::create_frame_sync_objects(uint32_t count) {
    destroy_frame_sync_objects();
    frames_.resize(count);

    VkCommandPoolCreateInfo pool_info{};
    pool_info.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    pool_info.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT | VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pool_info.queueFamilyIndex = graphics_family_index_;

    VkSemaphoreCreateInfo sem_info{};
    sem_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;

    VkFenceCreateInfo fence_info{};
    fence_info.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fence_info.flags = VK_FENCE_CREATE_SIGNALED_BIT;

    for (uint32_t i = 0; i < count; ++i) {
        check_vk(vkCreateCommandPool(device_, &pool_info, nullptr, &frames_[i].command_pool),
                 "vkCreateCommandPool");

        VkCommandBufferAllocateInfo alloc_info{};
        alloc_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        alloc_info.commandPool = frames_[i].command_pool;
        alloc_info.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        alloc_info.commandBufferCount = 1;
        check_vk(vkAllocateCommandBuffers(device_, &alloc_info, &frames_[i].command_buffer),
                 "vkAllocateCommandBuffers");

        check_vk(vkCreateSemaphore(device_, &sem_info, nullptr, &frames_[i].image_available),
                 "vkCreateSemaphore(image_available)");
        check_vk(vkCreateSemaphore(device_, &sem_info, nullptr, &frames_[i].render_finished),
                 "vkCreateSemaphore(render_finished)");
        check_vk(vkCreateFence(device_, &fence_info, nullptr, &frames_[i].in_flight_fence),
                 "vkCreateFence");
    }
}

void VkContext::destroy_frame_sync_objects() {
    for (auto& f : frames_) {
        if (device_ == VK_NULL_HANDLE) break;
        if (f.in_flight_fence != VK_NULL_HANDLE) vkDestroyFence(device_, f.in_flight_fence, nullptr);
        if (f.render_finished != VK_NULL_HANDLE) vkDestroySemaphore(device_, f.render_finished, nullptr);
        if (f.image_available != VK_NULL_HANDLE) vkDestroySemaphore(device_, f.image_available, nullptr);
        if (f.command_pool != VK_NULL_HANDLE) vkDestroyCommandPool(device_, f.command_pool, nullptr);
    }
    frames_.clear();
}

} // namespace ps5::gfx
