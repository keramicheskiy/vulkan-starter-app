#include "application.hpp"

#define GLM_FORCE_DEPTH_ZERO_TO_ONE
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <imgui.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <iostream>

namespace application {
namespace {
using graphics::internal::context;

struct Vertex {
    glm::vec3 position;
    glm::vec3 color;
};

// Four vertices per face keep each face a single color.
const glm::vec3 corners[] = {
    {-1,-1,-1}, {1,-1,-1}, {1,1,-1}, {-1,1,-1},
    {-1,-1, 1}, {1,-1, 1}, {1,1, 1}, {-1,1, 1},
};
const int faces[6][4] = {
    {4,5,6,7}, {1,0,3,2}, {5,1,2,6},
    {0,4,7,3}, {7,6,2,3}, {0,1,5,4},
};
const glm::vec3 colors[] = {
    {0.12f,0.65f,0.85f}, {0.75f,0.30f,0.22f}, {0.12f,0.40f,0.68f},
    {0.25f,0.70f,0.55f}, {0.90f,0.72f,0.30f}, {0.52f,0.35f,0.68f},
};
struct Mesh {
    std::array<Vertex, 24> vertices;
    std::array<uint16_t, 36> indices;
};

VkBuffer meshBuffer{};
VmaAllocation meshAllocation{};
VkPipelineLayout layout{};
VkPipeline pipeline{};
float rotationDegrees = 0;
bool orthographic = false;

bool createMesh() {
    Mesh mesh{};
    constexpr int triangles[] = {0, 1, 2, 2, 3, 0};
    for (int face = 0; face < 6; ++face) {
        for (int i = 0; i < 4; ++i)
            mesh.vertices[4 * face + i] = {corners[faces[face][i]], colors[face]};
        for (int i = 0; i < 6; ++i)
            mesh.indices[6 * face + i] = uint16_t(4 * face + triangles[i]);
    }
    const VkBufferCreateInfo info{
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
        .size = sizeof(mesh),
        .usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
    };
    const VmaAllocationCreateInfo memory{
        .flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT,
        .usage = VMA_MEMORY_USAGE_AUTO,
    };
    if (vmaCreateBuffer(context.allocator, &info, &memory, &meshBuffer,
                        &meshAllocation, nullptr) != VK_SUCCESS)
        return false;
    return vmaCopyMemoryToAllocation(context.allocator, &mesh, meshAllocation,
                                     0, sizeof(mesh)) == VK_SUCCESS;
}

constexpr uint32_t vertexCode[] = {
#include "cube.vert.inc"
};
constexpr uint32_t fragmentCode[] = {
#include "cube.frag.inc"
};

VkShaderModule shaderModule(const uint32_t* code, size_t bytes) {
    const VkShaderModuleCreateInfo info{
        .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
        .codeSize = bytes, .pCode = code,
    };
    VkShaderModule module{};
    if (vkCreateShaderModule(context.device, &info, nullptr, &module) != VK_SUCCESS)
        return VK_NULL_HANDLE;
    return module;
}

bool createPipeline(VkShaderModule vertex, VkShaderModule fragment) {
    const VkPushConstantRange transform{VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(glm::mat4)};
    const VkPipelineLayoutCreateInfo layoutInfo{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .pushConstantRangeCount = 1, .pPushConstantRanges = &transform,
    };
    if (vkCreatePipelineLayout(context.device, &layoutInfo, nullptr, &layout) != VK_SUCCESS)
        return false;
    const VkPipelineShaderStageCreateInfo stages[] = {
        {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
         .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = vertex, .pName = "main"},
        {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
         .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = fragment, .pName = "main"},
    };
    const VkVertexInputBindingDescription binding{0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX};
    const VkVertexInputAttributeDescription attributes[] = {
        {0, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, position)},
        {1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, color)},
    };
    const VkPipelineVertexInputStateCreateInfo inputs{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
        .vertexBindingDescriptionCount = 1, .pVertexBindingDescriptions = &binding,
        .vertexAttributeDescriptionCount = 2, .pVertexAttributeDescriptions = attributes,
    };
    const VkPipelineInputAssemblyStateCreateInfo assembly{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
        .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST,
    };
    const VkPipelineViewportStateCreateInfo viewport{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
        .viewportCount = 1, .scissorCount = 1,
    };
    const VkPipelineRasterizationStateCreateInfo raster{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
        .polygonMode = VK_POLYGON_MODE_FILL, .cullMode = VK_CULL_MODE_NONE, .lineWidth = 1,
    };
    const VkPipelineMultisampleStateCreateInfo samples{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
        .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT,
    };
    const VkPipelineDepthStencilStateCreateInfo depth{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO,
        .depthTestEnable = VK_TRUE, .depthWriteEnable = VK_TRUE, .depthCompareOp = VK_COMPARE_OP_LESS,
    };
    const VkPipelineColorBlendAttachmentState color{.colorWriteMask =
        VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT};
    const VkPipelineColorBlendStateCreateInfo blend{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
        .attachmentCount = 1, .pAttachments = &color,
    };
    const VkDynamicState states[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    const VkPipelineDynamicStateCreateInfo dynamic{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
        .dynamicStateCount = 2, .pDynamicStates = states,
    };
    const VkGraphicsPipelineCreateInfo info{
        .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
        .stageCount = 2, .pStages = stages, .pVertexInputState = &inputs,
        .pInputAssemblyState = &assembly, .pViewportState = &viewport,
        .pRasterizationState = &raster, .pMultisampleState = &samples,
        .pDepthStencilState = &depth, .pColorBlendState = &blend, .pDynamicState = &dynamic,
        .layout = layout, .renderPass = context.render_pass,
    };
    return vkCreateGraphicsPipelines(context.device, VK_NULL_HANDLE, 1, &info,
                                     nullptr, &pipeline) == VK_SUCCESS;
}

void drawCube(VkCommandBuffer cmd, VkExtent2D extent) {
    const float aspect = float(extent.width) / float(extent.height);
    glm::mat4 projection = orthographic
        ? glm::ortho(-2.5f * aspect, 2.5f * aspect, -2.5f, 2.5f, 0.1f, 50.0f)
        : glm::perspective(glm::radians(45.0f), aspect, 0.1f, 50.0f);
    projection[1][1] *= -1; // Vulkan viewport Y points down.
    const auto view = glm::lookAt(glm::vec3(3, 2.4f, 4), glm::vec3(0), glm::vec3(0, 1, 0));
    const auto model = glm::rotate(glm::mat4(1), glm::radians(rotationDegrees), glm::vec3(0, 1, 0));
    const auto mvp = projection * view * model;

    const VkViewport viewport{0, 0, float(extent.width), float(extent.height), 0, 1};
    const VkRect2D scissor{{0, 0}, extent};
    const VkDeviceSize offset = offsetof(Mesh, vertices);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    vkCmdSetViewport(cmd, 0, 1, &viewport);
    vkCmdSetScissor(cmd, 0, 1, &scissor);
    vkCmdBindVertexBuffers(cmd, 0, 1, &meshBuffer, &offset);
    vkCmdBindIndexBuffer(cmd, meshBuffer, offsetof(Mesh, indices), VK_INDEX_TYPE_UINT16);
    vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(mvp), &mvp);
    vkCmdDrawIndexed(cmd, 36, 1, 0, 0, 0);
}
} // namespace

bool initialize() {
    const auto vertex = shaderModule(vertexCode, sizeof(vertexCode));
    const auto fragment = shaderModule(fragmentCode, sizeof(fragmentCode));
    const bool ready = vertex && fragment && createMesh() && createPipeline(vertex, fragment);
    vkDestroyShaderModule(context.device, vertex, nullptr);
    vkDestroyShaderModule(context.device, fragment, nullptr);
    if (!ready) {
        std::cerr << "Failed to initialize cube geometry or pipeline\n";
        shutdown();
    }
    return ready;
}

void shutdown() {
    vkQueueWaitIdle(context.graphics_queue);
    vkDestroyPipeline(context.device, pipeline, nullptr);
    vkDestroyPipelineLayout(context.device, layout, nullptr);
    vmaDestroyBuffer(context.allocator, meshBuffer, meshAllocation);
}

void update(double) {
    ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_FirstUseEver);
    ImGui::Begin("Lab 1 - Cube", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
    ImGui::Checkbox("Orthographic projection", &orthographic);
    ImGui::SliderFloat("Rotation Y", &rotationDegrees, -180, 180, "%.0f deg");
    ImGui::End();
}

void render(const graphics::internal::FrameData& fd) {
	const auto& context = graphics::internal::context;
	// prepare() has waited for the previous frame before we reuse this buffer.
	vkResetCommandBuffer(fd.command_buffer, 0);
	const VkCommandBufferBeginInfo begin = {
		.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
		.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
	};
	vkBeginCommandBuffer(fd.command_buffer, &begin);

	const VkClearValue clear_values[] = {
		{ .color = { { 0.0f, 0.0f, 0.0f, 1.0f } } },
		{ .depthStencil = { 1.0f, 0 } },
	};
	const VkRenderPassBeginInfo render_pass = {
		.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
		.renderPass = context.render_pass,
		.framebuffer = fd.framebuffer,
		.renderArea = { .extent = context.swapchain_extent },
		.clearValueCount = 2,
		.pClearValues = clear_values,
	};
	vkCmdBeginRenderPass(fd.command_buffer, &render_pass, VK_SUBPASS_CONTENTS_INLINE);
	drawCube(fd.command_buffer, context.swapchain_extent);
	vkCmdEndRenderPass(fd.command_buffer);
	vkEndCommandBuffer(fd.command_buffer);
}

} // namespace application
