#pragma once

#include "graphics_internal.hpp"

namespace application {

struct CubeAssets {
    VkBuffer mesh{};
    VmaAllocation meshMemory{};
    VkImage image{};
    VmaAllocation imageMemory{};
    VkImageView view{};
    VkSampler sampler{};
};

bool uploadCubeAssets(CubeAssets& assets, const void* mesh, VkDeviceSize meshBytes);
void destroyCubeAssets(const CubeAssets& assets);

} // namespace application
