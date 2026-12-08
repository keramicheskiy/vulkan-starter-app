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
    glm::vec3 normal;
};

// Four vertices per face keep each face flat shaded.
const glm::vec3 corners[] = {
    {-1,-1,-1}, {1,-1,-1}, {1,1,-1}, {-1,1,-1},
    {-1,-1, 1}, {1,-1, 1}, {1,1, 1}, {-1,1, 1},
};
const int faces[6][4] = {
    {4,5,6,7}, {1,0,3,2}, {5,1,2,6},
    {0,4,7,3}, {7,6,2,3}, {0,1,5,4},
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

// These vec4 fields follow the std140 layout in cube.frag.
struct Lighting {
    glm::vec4 eyePosition, towardCameraOrtho, towardLight;
    glm::vec4 lightRadiance, ambientRadiance, albedo, specular;
};
struct Transform {
    glm::mat4 model, viewProjection;
};
static_assert(sizeof(Lighting) == 7 * 16 && sizeof(Transform) == 128);

struct Camera {
    glm::vec3 position{3, 2.4f, 4};
    float yaw = -126.87f, pitch = -25.64f, fov = 45;
};
struct Sun {
    float azimuth = 50, elevation = 54, intensity = 0.9f;
    glm::vec3 color{1.0f, 0.94f, 0.84f};
    glm::vec3 ambientColor{1};
    float ambientIntensity = 0.14f;
};
struct Material {
    glm::vec3 albedo{0.12f, 0.52f, 0.76f};
    glm::vec3 specular{0.65f};
    float shininess = 32;
};
Camera camera;
Sun sun;
Material material;
VkDescriptorSetLayout lightingLayout{};
VkDescriptorPool descriptorPool{};
VkDescriptorSet lightingSet{};
VkBuffer lightingBuffer{};
VmaAllocation lightingAllocation{};

glm::vec3 direction(float yawDegrees, float pitchDegrees) {
    const float yaw = glm::radians(yawDegrees);
    const float pitch = glm::radians(pitchDegrees);
    return {glm::cos(pitch) * glm::cos(yaw), glm::sin(pitch), glm::cos(pitch) * glm::sin(yaw)};
}

bool createLightingResources() {
    const VkBufferCreateInfo bufferInfo{
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = sizeof(Lighting),
        .usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
    };
    const VmaAllocationCreateInfo memory{
        .flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT,
        .usage = VMA_MEMORY_USAGE_AUTO,
    };
    if (vmaCreateBuffer(context.allocator, &bufferInfo, &memory, &lightingBuffer,
                        &lightingAllocation, nullptr) != VK_SUCCESS)
        return false;
    const VkDescriptorSetLayoutBinding binding{0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1,
                                               VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    const VkDescriptorSetLayoutCreateInfo layoutInfo{
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
        .bindingCount = 1, .pBindings = &binding,
    };
    if (vkCreateDescriptorSetLayout(context.device, &layoutInfo, nullptr, &lightingLayout) != VK_SUCCESS)
        return false;
    const VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1};
    const VkDescriptorPoolCreateInfo poolInfo{
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 1,
        .poolSizeCount = 1, .pPoolSizes = &size,
    };
    if (vkCreateDescriptorPool(context.device, &poolInfo, nullptr, &descriptorPool) != VK_SUCCESS)
        return false;
    const VkDescriptorSetAllocateInfo allocInfo{
        .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = descriptorPool,
        .descriptorSetCount = 1, .pSetLayouts = &lightingLayout,
    };
    if (vkAllocateDescriptorSets(context.device, &allocInfo, &lightingSet) != VK_SUCCESS)
        return false;
    const VkDescriptorBufferInfo buffer{lightingBuffer, 0, sizeof(Lighting)};
    const VkWriteDescriptorSet write{
        .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = lightingSet, .dstBinding = 0,
        .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .pBufferInfo = &buffer,
    };
    vkUpdateDescriptorSets(context.device, 1, &write, 0, nullptr);
    return true;
}

bool createMesh() {
    Mesh mesh{};
    constexpr int triangles[] = {0, 1, 2, 2, 3, 0};
    for (int face = 0; face < 6; ++face) {
        const int* f = faces[face];
        const auto normal = glm::normalize(glm::cross(corners[f[1]] - corners[f[0]],
                                                      corners[f[2]] - corners[f[0]]));
        for (int i = 0; i < 4; ++i)
            mesh.vertices[4 * face + i] = {corners[faces[face][i]], normal};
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
    const VkPushConstantRange transform{VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(Transform)};
    const VkPipelineLayoutCreateInfo layoutInfo{
        .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
        .setLayoutCount = 1, .pSetLayouts = &lightingLayout,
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
        {1, 0, VK_FORMAT_R32G32B32_SFLOAT, offsetof(Vertex, normal)},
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
        : glm::perspective(glm::radians(camera.fov), aspect, 0.1f, 50.0f);
    projection[1][1] *= -1; // Vulkan viewport Y points down.
    const auto forward = direction(camera.yaw, camera.pitch);
    const auto view = glm::lookAt(camera.position, camera.position + forward, glm::vec3(0, 1, 0));
    const auto model = glm::rotate(glm::mat4(1), glm::radians(rotationDegrees), glm::vec3(0, 1, 0));
    const Transform transform{model, projection * view};
    const Lighting lighting{
        glm::vec4(camera.position, 1), glm::vec4(-forward, orthographic ? 1.0f : 0.0f),
        glm::vec4(direction(sun.azimuth, sun.elevation), 0),
        glm::vec4(sun.color * sun.intensity, 0), glm::vec4(sun.ambientColor * sun.ambientIntensity, 0),
        glm::vec4(material.albedo, 1), glm::vec4(material.specular, material.shininess),
    };
    // prepare() waited for the single in-flight frame before this host write.
    if (vmaCopyMemoryToAllocation(context.allocator, &lighting, lightingAllocation, 0,
                                  sizeof(lighting)) != VK_SUCCESS) {
        std::cerr << "Failed to update lighting uniform buffer\n";
        return;
    }

    const VkViewport viewport{0, 0, float(extent.width), float(extent.height), 0, 1};
    const VkRect2D scissor{{0, 0}, extent};
    const VkDeviceSize offset = offsetof(Mesh, vertices);
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
    vkCmdSetViewport(cmd, 0, 1, &viewport);
    vkCmdSetScissor(cmd, 0, 1, &scissor);
    vkCmdBindVertexBuffers(cmd, 0, 1, &meshBuffer, &offset);
    vkCmdBindIndexBuffer(cmd, meshBuffer, offsetof(Mesh, indices), VK_INDEX_TYPE_UINT16);
    vkCmdPushConstants(cmd, layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(transform), &transform);
    vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, layout, 0, 1, &lightingSet, 0, nullptr);
    vkCmdDrawIndexed(cmd, 36, 1, 0, 0, 0);
}
} // namespace

bool initialize() {
    const auto vertex = shaderModule(vertexCode, sizeof(vertexCode));
    const auto fragment = shaderModule(fragmentCode, sizeof(fragmentCode));
    const bool ready = vertex && fragment && createMesh() && createLightingResources() && createPipeline(vertex, fragment);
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
    vkDestroyDescriptorPool(context.device, descriptorPool, nullptr);
    vkDestroyDescriptorSetLayout(context.device, lightingLayout, nullptr);
    vmaDestroyBuffer(context.allocator, lightingBuffer, lightingAllocation);
    vmaDestroyBuffer(context.allocator, meshBuffer, meshAllocation);
}

void update(double) {
    ImGui::SetNextWindowPos(ImVec2(12, 12), ImGuiCond_FirstUseEver);
    ImGui::Begin("Lab 2 - Camera and lighting", nullptr, ImGuiWindowFlags_AlwaysAutoResize);
    if (ImGui::BeginTabBar("Controls")) {
        if (ImGui::BeginTabItem("Camera")) {
            ImGui::DragFloat3("Position", &camera.position.x, 0.025f);
            ImGui::SliderFloat("Yaw", &camera.yaw, -180, 180, "%.1f deg");
            ImGui::SliderFloat("Pitch", &camera.pitch, -89, 89, "%.1f deg", ImGuiSliderFlags_AlwaysClamp);
            ImGui::Checkbox("Orthographic projection", &orthographic);
            ImGui::BeginDisabled(orthographic);
            ImGui::SliderFloat("Field of view", &camera.fov, 20, 100, "%.0f deg", ImGuiSliderFlags_AlwaysClamp);
            ImGui::EndDisabled();
            if (ImGui::Button("Reset camera")) {
                camera = Camera{};
                orthographic = false;
            }
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Light")) {
            ImGui::SliderFloat("Sun azimuth", &sun.azimuth, -180, 180, "%.0f deg");
            ImGui::SliderFloat("Sun elevation", &sun.elevation, -90, 90, "%.0f deg");
            ImGui::ColorEdit3("Sun color", &sun.color.x);
            ImGui::SliderFloat("Intensity", &sun.intensity, 0, 3, "%.2f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::ColorEdit3("Ambient color", &sun.ambientColor.x);
            ImGui::SliderFloat("Ambient intensity", &sun.ambientIntensity, 0, 1, "%.2f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Material")) {
            ImGui::ColorEdit3("Albedo", &material.albedo.x);
            ImGui::ColorEdit3("Specular color", &material.specular.x);
            ImGui::SliderFloat("Shininess", &material.shininess, 1, 128, "%.0f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Cube rotation Y", &rotationDegrees, -180, 180, "%.0f deg");
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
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
