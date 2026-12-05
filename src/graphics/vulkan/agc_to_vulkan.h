#pragma once

#include "graphics/vulkan/vk_context.h"

#include <vulkan/vulkan.h>
#include <array>
#include <cstdint>
#include <vector>

namespace ps5::gfx {

struct AgcViewport {
    float x = 0.0f;
    float y = 0.0f;
    float width = 1280.0f;
    float height = 720.0f;
    float min_depth = 0.0f;
    float max_depth = 1.0f;
};

struct AgcScissor {
    int32_t x = 0;
    int32_t y = 0;
    uint32_t width = 1280;
    uint32_t height = 720;
};

struct AgcDrawCommand {
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkPipelineLayout pipeline_layout = VK_NULL_HANDLE;
    VkDescriptorSet descriptor_set = VK_NULL_HANDLE;
    uint32_t set_index = 0;

    VkBuffer vertex_buffer = VK_NULL_HANDLE;
    VkDeviceSize vertex_offset = 0;
    VkBuffer index_buffer = VK_NULL_HANDLE;
    VkDeviceSize index_offset = 0;
    VkIndexType index_type = VK_INDEX_TYPE_UINT32;

    uint32_t vertex_or_index_count = 0;
    uint32_t instance_count = 1;
    uint32_t first_vertex_or_index = 0;
    int32_t vertex_offset_indexed = 0;
    uint32_t first_instance = 0;
    bool indexed = false;

    AgcViewport viewport{};
    AgcScissor scissor{};
};

struct AgcFrameSubmission {
    std::vector<AgcDrawCommand> draws;
    std::array<float, 4> clear_color = {0.04f, 0.05f, 0.08f, 1.0f};
};

class AgcToVulkanTranslator {
public:
    explicit AgcToVulkanTranslator(VkContext& context);

    // Acquires swapchain image, translates AGC draw commands into Vulkan 1.3 dynamic rendering,
    // submits to the graphics queue, and presents to the Windows 10 swapchain.
    bool render_frame(uint32_t frame_index, const AgcFrameSubmission& frame);

private:
    void transition_image_layout(
        VkCommandBuffer cmd,
        VkImage image,
        VkImageLayout old_layout,
        VkImageLayout new_layout,
        VkPipelineStageFlags2 src_stage,
        VkAccessFlags2 src_access,
        VkPipelineStageFlags2 dst_stage,
        VkAccessFlags2 dst_access);

    VkContext& context_;
};

} // namespace ps5::gfx
