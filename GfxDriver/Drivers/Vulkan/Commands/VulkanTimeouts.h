#pragma once

#include <cstdint>
#include <limits>

namespace gfx {

// Max timeout in milliseconds
static constexpr uint64_t kMaxCommandTimeoutMS = 60000;  // 60 seconds

// CommandBuffer destructor
static constexpr uint64_t kVulkanCommandBufferDestructorTimeout = kMaxCommandTimeoutMS;

// Executor command buffers
static constexpr uint64_t kVulkanExecutorCommandTimeout = kMaxCommandTimeoutMS;

// StagingContext transfers to / from device
static constexpr uint64_t kVulkanStagingCommandTimeout = kMaxCommandTimeoutMS;

// TextureTransferContext, all vulkan operations
static constexpr uint64_t kVulkanTextureTransferContextTimeout = kMaxCommandTimeoutMS;

}  // namespace gfx
