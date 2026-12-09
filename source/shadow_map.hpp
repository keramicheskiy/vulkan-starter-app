#pragma once
#include "graphics_internal.hpp"

namespace application {
struct ShadowMap {
    static constexpr uint32_t size = 2048;
    VkFormat format{};
    VkImage image{};
    VmaAllocation allocation{};
    VkImageView view{};
    VkSampler sampler{};

    bool initialize();
    void begin(VkCommandBuffer cmd) const;
    void end(VkCommandBuffer cmd) const;
    void destroy() const;
};
}
