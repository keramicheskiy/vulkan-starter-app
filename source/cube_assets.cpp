#include "cube_assets.hpp"

#include <png.h>
#include <filesystem>
#include <iostream>
#include <vector>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#elif defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#endif

namespace application {
namespace {
using graphics::internal::context;
constexpr VkFormat textureFormat = VK_FORMAT_R8G8B8A8_SRGB;

std::filesystem::path texturePath() {
#if defined(__APPLE__)
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::vector<char> path(size);
    if (_NSGetExecutablePath(path.data(), &size) != 0) return {};
    auto exe = std::filesystem::path(path.data());
#elif defined(_WIN32)
    std::vector<wchar_t> path(32768);
    DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (length == 0 || length == path.size()) return {};
    auto exe = std::filesystem::path(path.data());
#else
    auto exe = std::filesystem::path("/proc/self/exe");
#endif
    std::error_code error;
    auto absolute = std::filesystem::canonical(exe, error);
    if (error) return {};
    return absolute.parent_path() / "cube-albedo.png";
}

struct Upload {
    VkBuffer staging{};
    VmaAllocation memory{};
    VkCommandPool pool{};
    ~Upload() {
        vkDestroyCommandPool(context.device, pool, nullptr);
        vmaDestroyBuffer(context.allocator, staging, memory);
    }
};

bool copyToGpu(Upload& upload, const CubeAssets& assets, VkDeviceSize meshBytes,
               VkDeviceSize pixelOffset, uint32_t width, uint32_t height) {
    const VkCommandPoolCreateInfo pool{
        .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT, .queueFamilyIndex = context.graphics_queue_index,
    };
    if (vkCreateCommandPool(context.device, &pool, nullptr, &upload.pool) != VK_SUCCESS) return false;
    const VkCommandBufferAllocateInfo allocation{
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = upload.pool,
        .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1,
    };
    VkCommandBuffer cmd{};
    if (vkAllocateCommandBuffers(context.device, &allocation, &cmd) != VK_SUCCESS) return false;
    const VkCommandBufferBeginInfo begin{
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
    };
    if (vkBeginCommandBuffer(cmd, &begin) != VK_SUCCESS) return false;

    const VkBufferCopy meshCopy{0, 0, meshBytes};
    vkCmdCopyBuffer(cmd, upload.staging, assets.mesh, 1, &meshCopy);
    VkImageMemoryBarrier imageBarrier{
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = assets.image, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
    };
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         0, 0, nullptr, 0, nullptr, 1, &imageBarrier);
    const VkBufferImageCopy pixels{
        .bufferOffset = pixelOffset, .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
        .imageExtent = {width, height, 1},
    };
    vkCmdCopyBufferToImage(cmd, upload.staging, assets.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &pixels);

    const VkBufferMemoryBarrier meshBarrier{
        .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .dstAccessMask = VK_ACCESS_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_INDEX_READ_BIT,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .buffer = assets.mesh, .size = meshBytes,
    };
    imageBarrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    imageBarrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    imageBarrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    imageBarrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    vkCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_VERTEX_INPUT_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                         0, 0, nullptr, 1, &meshBarrier, 1, &imageBarrier);
    if (vkEndCommandBuffer(cmd) != VK_SUCCESS) return false;
    const VkSubmitInfo submit{
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd,
    };
    return vkQueueSubmit(context.graphics_queue, 1, &submit, VK_NULL_HANDLE) == VK_SUCCESS &&
           vkQueueWaitIdle(context.graphics_queue) == VK_SUCCESS;
}
} // namespace

bool uploadCubeAssets(CubeAssets& assets, const void* mesh, VkDeviceSize meshBytes) {
    const auto path = texturePath();
    png_image png{};
    png.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_file(&png, path.string().c_str())) {
        std::cerr << "Cannot load " << path << ": " << png.message << '\n';
        png_image_free(&png);
        return false;
    }
    png.format = PNG_FORMAT_RGBA;
    const auto width = png.width, height = png.height;
    std::vector<png_byte> pixels(PNG_IMAGE_SIZE(png));
    const bool decoded = png_image_finish_read(&png, nullptr, pixels.data(), 0, nullptr) != 0;
    if (!decoded) std::cerr << "Cannot decode " << path << ": " << png.message << '\n';
    png_image_free(&png);
    if (!decoded) return false;

    Upload upload;
    const VkDeviceSize pixelOffset = (meshBytes + 3) & ~VkDeviceSize(3);
    const VkBufferCreateInfo staging{
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = pixelOffset + pixels.size(),
        .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
    };
    const VmaAllocationCreateInfo host{
        .flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT, .usage = VMA_MEMORY_USAGE_AUTO,
    };
    if (vmaCreateBuffer(context.allocator, &staging, &host, &upload.staging, &upload.memory, nullptr) != VK_SUCCESS ||
        vmaCopyMemoryToAllocation(context.allocator, mesh, upload.memory, 0, meshBytes) != VK_SUCCESS ||
        vmaCopyMemoryToAllocation(context.allocator, pixels.data(), upload.memory, pixelOffset, pixels.size()) != VK_SUCCESS)
        return false;

    const VmaAllocationCreateInfo gpu{
        .usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE, .requiredFlags = VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
    };
    const VkBufferCreateInfo buffer{
        .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = meshBytes,
        .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
    };
    if (vmaCreateBuffer(context.allocator, &buffer, &gpu, &assets.mesh, &assets.meshMemory, nullptr) != VK_SUCCESS)
        return false;
    const VkImageCreateInfo image{
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = textureFormat,
        .extent = {width, height, 1}, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL, .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
    };
    if (vmaCreateImage(context.allocator, &image, &gpu, &assets.image, &assets.imageMemory, nullptr) != VK_SUCCESS ||
        !copyToGpu(upload, assets, meshBytes, pixelOffset, width, height)) return false;

    const VkImageViewCreateInfo view{
        .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = assets.image,
        .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = textureFormat,
        .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
    };
    const VkSamplerCreateInfo sampler{
        .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
        .magFilter = VK_FILTER_LINEAR, .minFilter = VK_FILTER_LINEAR,
        .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
        .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
    };
    return vkCreateImageView(context.device, &view, nullptr, &assets.view) == VK_SUCCESS &&
           vkCreateSampler(context.device, &sampler, nullptr, &assets.sampler) == VK_SUCCESS;
}

void destroyCubeAssets(const CubeAssets& assets) {
    vkDestroySampler(context.device, assets.sampler, nullptr);
    vkDestroyImageView(context.device, assets.view, nullptr);
    vmaDestroyImage(context.allocator, assets.image, assets.imageMemory);
    vmaDestroyBuffer(context.allocator, assets.mesh, assets.meshMemory);
}
} // namespace application
