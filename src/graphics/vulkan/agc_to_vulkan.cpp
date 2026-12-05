#include "graphics/vulkan/agc_to_vulkan.h"

#include <stdexcept>
#include <string>

namespace ps5::gfx {

namespace {

void check_vk(VkResult result, const char* expr) {
    if (result != VK_SUCCESS) {
        throw std::runtime_error(std::string("Vulkan call failed (") + expr +
                                 "), VkResult=" + std::to_string(static_cast<int>(result)));
    }
}

} // namespace

AgcToVulkanTranslator::AgcToVulkanTranslator(VkContext& context) : context_(context) {}

void AgcToVulkanTranslator::transition_image_layout(
    VkCommandBuffer cmd,
    VkImage image,
    VkImageLayout old_layout,
    VkImageLayout new_layout,
    VkPipelineStageFlags2 src_stage,
    VkAccessFlags2 src_access,
    VkPipelineStageFlags2 dst_stage,
    VkAccessFlags2 dst_access) {
    VkImageMemoryBarrier2 barrier{};
    barrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    barrier.srcStageMask = src_stage;
    barrier.srcAccessMask = src_access;
    barrier.dstStageMask = dst_stage;
    barrier.dstAccessMask = dst_access;
    barrier.oldLayout = old_layout;
    barrier.newLayout = new_layout;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = image;
    barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    barrier.subresourceRange.baseMipLevel = 0;
    barrier.subresourceRange.levelCount = 1;
    barrier.subresourceRange.baseArrayLayer = 0;
    barrier.subresourceRange.layerCount = 1;

    VkDependencyInfo dep{};
    dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dep.imageMemoryBarrierCount = 1;
    dep.pImageMemoryBarriers = &barrier;

    vkCmdPipelineBarrier2(cmd, &dep);
}

bool AgcToVulkanTranslator::render_frame(uint32_t frame_index, const AgcFrameSubmission& frame) {
    VkDevice device = context_.device();
    VkSwapchainKHR swapchain = context_.swapchain();
    FrameSyncObjects& sync = context_.frame_sync(frame_index);

    check_vk(vkWaitForFences(device, 1, &sync.in_flight_fence, VK_TRUE, UINT64_MAX),
             "vkWaitForFences");

    uint32_t image_index = 0;
    VkResult acquire_res = vkAcquireNextImageKHR(
        device, swapchain, UINT64_MAX, sync.image_available, VK_NULL_HANDLE, &image_index);

    if (acquire_res == VK_ERROR_OUT_OF_DATE_KHR) {
        context_.recreate_swapchain(context_.swapchain_extent().width, context_.swapchain_extent().height);
        return false;
    }
    if (acquire_res != VK_SUCCESS && acquire_res != VK_SUBOPTIMAL_KHR) {
        check_vk(acquire_res, "vkAcquireNextImageKHR");
    }

    check_vk(vkResetFences(device, 1, &sync.in_flight_fence), "vkResetFences");

    VkCommandBuffer cmd = sync.command_buffer;
    check_vk(vkResetCommandBuffer(cmd, 0), "vkResetCommandBuffer");

    VkCommandBufferBeginInfo begin_info{};
    begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check_vk(vkBeginCommandBuffer(cmd, &begin_info), "vkBeginCommandBuffer");

    VkImage target_image = context_.swapchain_images()[image_index];
    VkImageView target_view = context_.swapchain_image_views()[image_index];
    VkExtent2D extent = context_.swapchain_extent();

    transition_image_layout(
        cmd,
        target_image,
        VK_IMAGE_LAYOUT_UNDEFINED,
        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT,
        VK_ACCESS_2_NONE,
        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
        VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT);

    VkRenderingAttachmentInfo color_attachment{};
    color_attachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    color_attachment.imageView = target_view;
    color_attachment.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    color_attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    color_attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    color_attachment.clearValue.color = {
        {frame.clear_color[0], frame.clear_color[1], frame.clear_color[2], frame.clear_color[3]}};

    VkRenderingInfo rendering_info{};
    rendering_info.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    rendering_info.renderArea.offset = {0, 0};
    rendering_info.renderArea.extent = extent;
    rendering_info.layerCount = 1;
    rendering_info.colorAttachmentCount = 1;
    rendering_info.pColorAttachments = &color_attachment;

    vkCmdBeginRendering(cmd, &rendering_info);

    for (const auto& draw : frame.draws) {
        if (draw.pipeline == VK_NULL_HANDLE) {
            continue;
        }

        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, draw.pipeline);

        if (draw.descriptor_set != VK_NULL_HANDLE && draw.pipeline_layout != VK_NULL_HANDLE) {
            vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, draw.pipeline_layout,
                                    draw.set_index, 1, &draw.descriptor_set, 0, nullptr);
        }

        VkViewport vp{};
        vp.x = draw.viewport.x;
        vp.y = draw.viewport.y;
        vp.width = draw.viewport.width > 0.0f ? draw.viewport.width : static_cast<float>(extent.width);
        vp.height = draw.viewport.height > 0.0f ? draw.viewport.height : static_cast<float>(extent.height);
        vp.minDepth = draw.viewport.min_depth;
        vp.maxDepth = draw.viewport.max_depth;
        vkCmdSetViewport(cmd, 0, 1, &vp);

        VkRect2D sc{};
        sc.offset = {draw.scissor.x, draw.scissor.y};
        sc.extent.width = draw.scissor.width > 0 ? draw.scissor.width : extent.width;
        sc.extent.height = draw.scissor.height > 0 ? draw.scissor.height : extent.height;
        vkCmdSetScissor(cmd, 0, 1, &sc);

        if (draw.vertex_buffer != VK_NULL_HANDLE) {
            vkCmdBindVertexBuffers(cmd, 0, 1, &draw.vertex_buffer, &draw.vertex_offset);
        }

        if (draw.indexed) {
            if (draw.index_buffer != VK_NULL_HANDLE) {
                vkCmdBindIndexBuffer(cmd, draw.index_buffer, draw.index_offset, draw.index_type);
            }
            vkCmdDrawIndexed(cmd, draw.vertex_or_index_count, draw.instance_count,
                             draw.first_vertex_or_index, draw.vertex_offset_indexed, draw.first_instance);
        } else {
            vkCmdDraw(cmd, draw.vertex_or_index_count, draw.instance_count,
                      draw.first_vertex_or_index, draw.first_instance);
        }
    }

    vkCmdEndRendering(cmd);

    transition_image_layout(
        cmd,
        target_image,
        VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
        VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
        VK_PIPELINE_STAGE_2_BOTTOM_OF_PIPE_BIT,
        VK_ACCESS_2_NONE);

    check_vk(vkEndCommandBuffer(cmd), "vkEndCommandBuffer");

    VkSemaphoreSubmitInfo wait_info{};
    wait_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    wait_info.semaphore = sync.image_available;
    wait_info.stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;

    VkCommandBufferSubmitInfo cmd_info{};
    cmd_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO;
    cmd_info.commandBuffer = cmd;

    VkSemaphoreSubmitInfo signal_info{};
    signal_info.sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO;
    signal_info.semaphore = sync.render_finished;
    signal_info.stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;

    VkSubmitInfo2 submit_info{};
    submit_info.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2;
    submit_info.waitSemaphoreInfoCount = 1;
    submit_info.pWaitSemaphoreInfos = &wait_info;
    submit_info.commandBufferInfoCount = 1;
    submit_info.pCommandBufferInfos = &cmd_info;
    submit_info.signalSemaphoreInfoCount = 1;
    submit_info.pSignalSemaphoreInfos = &signal_info;

    check_vk(vkQueueSubmit2(context_.graphics_queue(), 1, &submit_info, sync.in_flight_fence),
             "vkQueueSubmit2");

    VkPresentInfoKHR present_info{};
    present_info.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    present_info.waitSemaphoreCount = 1;
    present_info.pWaitSemaphores = &sync.render_finished;
    present_info.swapchainCount = 1;
    present_info.pSwapchains = &swapchain;
    present_info.pImageIndices = &image_index;

    VkResult present_res = vkQueuePresentKHR(context_.graphics_queue(), &present_info);
    if (present_res == VK_ERROR_OUT_OF_DATE_KHR || present_res == VK_SUBOPTIMAL_KHR) {
        context_.recreate_swapchain(context_.swapchain_extent().width, context_.swapchain_extent().height);
        return false;
    }
    check_vk(present_res, "vkQueuePresentKHR");
    return true;
}

} // namespace ps5::gfx
