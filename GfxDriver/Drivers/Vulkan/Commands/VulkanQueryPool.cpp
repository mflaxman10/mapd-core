#include "GfxDriver/Drivers/Vulkan/Commands/VulkanQueryPool.h"

#include "GfxDriver/Commands/QueryPool.h"
#include "GfxDriver/Drivers/Vulkan/VulkanDeviceContext.h"
#include "GfxDriver/Drivers/Vulkan/VulkanResult.h"

namespace gfx {

VulkanQueryPool::VulkanQueryPool(const DeviceContext& device_context,
                                 std::string_view resource_tracking_string,
                                 Type type,
                                 uint32_t size)
    : QueryPool(device_context, resource_tracking_string)
    , type_{type}
    , size_{size}
    , vk_query_pool_{VK_NULL_HANDLE}
    , timestamp_period_{device_context.getLimits().timestamp_period} {
  CHECK_LE(size, kQueryPoolMaxSize);

  VkQueryPoolCreateInfo ci{};
  ci.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
  ci.queryType = VK_QUERY_TYPE_TIMESTAMP;
  ci.queryCount = size;
  static_cast<const VulkanDeviceContext&>(getDeviceContext()).getHandle();
  CHECK_VKRESULT(
      vkCreateQueryPool(
          static_cast<const VulkanDeviceContext&>(getDeviceContext()).getHandle(),
          &ci,
          nullptr,
          &vk_query_pool_),
      "Creating QueryPool");
  setUsable();
  reset();
}

VulkanQueryPool::~VulkanQueryPool() {
  cleanupResource();
}

void VulkanQueryPool::cleanupResourceBase() {
  if (vk_query_pool_) {
    vkDestroyQueryPool(
        static_cast<const VulkanDeviceContext&>(getDeviceContext()).getHandle(),
        vk_query_pool_,
        nullptr);
    vk_query_pool_ = VK_NULL_HANDLE;
  }
}

void VulkanQueryPool::makeEmpty() {}

void VulkanQueryPool::reset(std::optional<uint32_t> first_query,
                            std::optional<uint32_t> query_count) {
  uint32_t first = first_query ? *first_query : 0;
  uint32_t count = query_count ? *query_count : size_;
  CHECK_LE(first + count, size_);
  vkResetQueryPool(
      static_cast<const VulkanDeviceContext&>(getDeviceContext()).getHandle(),
      vk_query_pool_,
      first,
      count);
}

std::vector<Timestamp> VulkanQueryPool::getTimestampResults(
    std::optional<uint32_t> first_query,
    std::optional<uint32_t> query_count,
    std::optional<GetResultMode> get_result_mode) {
  CHECK_EQ(type_, QueryPool::Type::kTimestamp);
  uint32_t first = first_query ? *first_query : 0;
  uint32_t count = query_count ? *query_count : size_;
  CHECK_LE(first + count, size_);

  size_t vector_size = count;
  uint32_t stride = sizeof(Timestamp);
  int flags = VK_QUERY_RESULT_64_BIT;
  if (get_result_mode) {
    switch (*get_result_mode) {
      case GetResultMode::kNone:
        break;
      case GetResultMode::kWait:
        flags = flags | VK_QUERY_RESULT_WAIT_BIT;
        break;
      case GetResultMode::kWithAvailability:
        flags = flags | VK_QUERY_RESULT_WITH_AVAILABILITY_BIT;
        stride *= 2;
        vector_size *= 2;
        break;
    }
  }

  std::vector<Timestamp> results(vector_size, 0);

  CHECK_VKRESULT(
      vkGetQueryPoolResults(
          static_cast<const VulkanDeviceContext&>(getDeviceContext()).getHandle(),
          vk_query_pool_,
          first,
          count,
          results.size() * stride,
          results.data(),
          stride,
          flags),
      "Getting QueryPool results");
  return results;
}

uint64_t VulkanQueryPool::timestampToMicroseconds(Timestamp timestamp) {
  return static_cast<uint64_t>(static_cast<double>(timestamp) * timestamp_period_) / 1000;
}

}  // namespace gfx
