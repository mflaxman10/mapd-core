#pragma once

#include <string_view>

#include <vulkan/vulkan.h>

#include "GfxDriver/Commands/QueryPool.h"

namespace gfx {

class VulkanQueryPool : public QueryPool {
 public:
  explicit VulkanQueryPool(const DeviceContext& device_context,
                           std::string_view resource_tracking_string,
                           Type type,
                           uint32_t size);
  ~VulkanQueryPool() override;

  // Resource methods
  ResourceHandle getResourceHandle() const override {
    return reinterpret_cast<ResourceHandle>(vk_query_pool_);
  }
  // QueryPool methods
  void reset(std::optional<uint32_t> first_query = std::nullopt,
             std::optional<uint32_t> query_count = std::nullopt) override;

  std::vector<Timestamp> getTimestampResults(
      std::optional<uint32_t> first_query = std::nullopt,
      std::optional<uint32_t> query_count = std::nullopt,
      std::optional<GetResultMode> get_result_mode = std::nullopt) override;

  uint64_t timestampToMicroseconds(Timestamp timestamp) override;

 protected:
  void cleanupResourceBase() override;
  void makeEmpty() override;

 private:
  Type type_;
  uint32_t size_;
  VkQueryPool vk_query_pool_;
  double timestamp_period_;
};

}  // namespace gfx
