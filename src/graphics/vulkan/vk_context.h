#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <vulkan/vulkan.h>
#include <vulkan/vulkan_win32.h>

#include <cstdint>
#include <string>
#include <vector>

namespace ps5::gfx {

struct VkContextConfig {
    std::string app_name = "ps5_launcher";
    uint32_t app_version = VK_MAKE_VERSION(0, 1, 0);
    uint32_t width = 1280;
    uint32_t height = 720;
    uint32_t frames_in_flight = 2;
    bool enable_validation = true;
    bool vsync = true;
};

struct FrameSyncObjects {
    VkCommandPool command_pool = VK_NULL_HANDLE;
    VkCommandBuffer command_buffer = VK_NULL_HANDLE;
    VkSemaphore image_available = VK_NULL_HANDLE;
    VkSemaphore render_finished = VK_NULL_HANDLE;
    VkFence in_flight_fence = VK_NULL_HANDLE;
};

class VkContext {
public:
    VkContext() = default;
    ~VkContext();

    VkContext(const VkContext&) = delete;
    VkContext& operator=(const VkContext&) = delete;
    VkContext(VkContext&&) = delete;
    VkContext& operator=(VkContext&&) = delete;

    void initialize(HINSTANCE hinstance, HWND hwnd, const VkContextConfig& config = {});
    void shutdown();

    void recreate_swapchain(uint32_t width, uint32_t height);
    void wait_idle() const;

    VkInstance instance() const noexcept { return instance_; }
    VkPhysicalDevice physical_device() const noexcept { return physical_device_; }
    VkDevice device() const noexcept { return device_; }
    VkQueue graphics_queue() const noexcept { return graphics_queue_; }
    uint32_t graphics_queue_family() const noexcept { return graphics_family_index_; }
    VkSwapchainKHR swapchain() const noexcept { return swapchain_; }
    VkFormat swapchain_format() const noexcept { return swapchain_format_; }
    VkExtent2D swapchain_extent() const noexcept { return swapchain_extent_; }
    uint32_t frames_in_flight() const noexcept { return frames_in_flight_; }

    const std::vector<VkImage>& swapchain_images() const noexcept { return swapchain_images_; }
    const std::vector<VkImageView>& swapchain_image_views() const noexcept { return swapchain_image_views_; }
    FrameSyncObjects& frame_sync(uint32_t frame_index) { return frames_[frame_index]; }

private:
    void create_instance(const VkContextConfig& config);
    void setup_debug_messenger();
    void create_surface(HINSTANCE hinstance, HWND hwnd);
    void pick_physical_device();
    void create_logical_device(const VkContextConfig& config);
    void create_swapchain(uint32_t width, uint32_t height, bool vsync);
    void create_swapchain_image_views();
    void destroy_swapchain();
    void create_frame_sync_objects(uint32_t count);
    void destroy_frame_sync_objects();

    VkInstance instance_ = VK_NULL_HANDLE;
    VkDebugUtilsMessengerEXT debug_messenger_ = VK_NULL_HANDLE;
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;
    VkPhysicalDevice physical_device_ = VK_NULL_HANDLE;
    VkDevice device_ = VK_NULL_HANDLE;

    uint32_t graphics_family_index_ = 0;
    VkQueue graphics_queue_ = VK_NULL_HANDLE;

    VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
    VkFormat swapchain_format_ = VK_FORMAT_B8G8R8A8_UNORM;
    VkColorSpaceKHR swapchain_color_space_ = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    VkExtent2D swapchain_extent_{0, 0};
    bool vsync_ = true;

    std::vector<VkImage> swapchain_images_;
    std::vector<VkImageView> swapchain_image_views_;

    uint32_t frames_in_flight_ = 2;
    std::vector<FrameSyncObjects> frames_;
    bool initialized_ = false;
};

} // namespace ps5::gfx
