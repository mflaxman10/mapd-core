#pragma once

#include "GfxDriver/Pipeline/PrimitiveAssembly.h"

#include <vulkan/vulkan.h>

namespace GfxDriver {
namespace Vulkan {

class VulkanPrimitiveAssembly : public PrimitiveAssembly {
 public:
  VulkanPrimitiveAssembly() = delete;
  VulkanPrimitiveAssembly(const DeviceContext& deviceCtx);
  ~VulkanPrimitiveAssembly();

  uint32_t numVertices() const final;
  uint32_t numIndices() const final;
  uint32_t numInstances() const final;
  bool isDirty() const final;

  // GL ONLY!
  void bindGLVertexArray() final { CHECK(false); }

  // experiments
  VkPipelineVertexInputStateCreateInfo* getPipelineVertexInputStateCreateInfo();
  VkPipelineInputAssemblyStateCreateInfo* getPipelineInputAssemblyStateCreateInfo();

 protected:
  void shutdown();
};

}  // namespace Vulkan
}  // namespace GfxDriver
