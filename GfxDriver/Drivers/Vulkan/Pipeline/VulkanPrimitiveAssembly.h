#ifndef GFXDRIVER_DRIVERS_VULKAN_PIPELINE_VULKANPRIMITIVEASSEMBLY_H_
#define GFXDRIVER_DRIVERS_VULKAN_PIPELINE_VULKANPRIMITIVEASSEMBLY_H_

#include <GfxDriver/Pipeline/PrimitiveAssembly.h>

#include <vulkan/vulkan.h>

namespace GfxDriver {
namespace Vulkan {

class VulkanPrimitiveAssembly : public PrimitiveAssembly {
 public:
  VulkanPrimitiveAssembly() = delete;
  VulkanPrimitiveAssembly(const DeviceContext& deviceCtx);
  ~VulkanPrimitiveAssembly();

  void initialize(const std::string& resourceTrackingString,
                  const VboLayoutAttrToShaderAttrMap& vboLayoutAttrToShaderAttrMap,
                  const GL::GLIndexBufferShPtr& iboPtr = nullptr) final;

  void initialize(const std::string& resourceTrackingString,
                  const VboLayoutAttrToShaderAttrMap& instancedAttrMap,
                  const VboLayoutAttrToShaderAttrMap& instancesAttrMap,
                  const uint32_t numInstancesPerAttr = 1,
                  const GL::GLIndexBufferShPtr& instancedIboPtr = nullptr) final;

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

#endif  // GFXDRIVER_DRIVERS_VULKAN_PIPELINE_VULKANPRIMITIVEASSEMBLY_H_
