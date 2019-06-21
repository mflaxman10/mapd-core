#include "VulkanPrimitiveAssembly.h"

namespace GfxDriver {
namespace Vulkan {

VulkanPrimitiveAssembly::VulkanPrimitiveAssembly(const DeviceContext& deviceCtx) {
  // presumably needs deviceCtx for access to shaders
}

VulkanPrimitiveAssembly::~VulkanPrimitiveAssembly() {
  shutdown();
}

void VulkanPrimitiveAssembly::initialize(
    const std::string& resourceTrackingString,
    const VboLayoutAttrToShaderAttrMap& vboLayoutAttrToShaderAttrMap,
    const GL::GLIndexBufferShPtr& iboPtr) {}

void VulkanPrimitiveAssembly::initialize(
    const std::string& resourceTrackingString,
    const VboLayoutAttrToShaderAttrMap& instancedAttrMap,
    const VboLayoutAttrToShaderAttrMap& instancesAttrMap,
    const uint32_t numInstancesPerAttr,
    const GL::GLIndexBufferShPtr& instancedIboPtr) {}

void VulkanPrimitiveAssembly::shutdown() {}

uint32_t VulkanPrimitiveAssembly::numVertices() const {
  return 0;
}

uint32_t VulkanPrimitiveAssembly::numIndices() const {
  return 0;
}

uint32_t VulkanPrimitiveAssembly::numInstances() const {
  return 0;
}

bool VulkanPrimitiveAssembly::isDirty() const {
  return true;
}

// experiments
// static structs obviously not practical

VkPipelineVertexInputStateCreateInfo*
VulkanPrimitiveAssembly::getPipelineVertexInputStateCreateInfo() {
  static VkPipelineVertexInputStateCreateInfo ci = {};
  ci.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
  ci.vertexBindingDescriptionCount = 1;
  ci.vertexAttributeDescriptionCount = 0;     // NYI
  ci.pVertexBindingDescriptions = nullptr;    // NYI
  ci.pVertexAttributeDescriptions = nullptr;  // NYI
  return &ci;
}

VkPipelineInputAssemblyStateCreateInfo*
VulkanPrimitiveAssembly::getPipelineInputAssemblyStateCreateInfo() {
  static VkPipelineInputAssemblyStateCreateInfo ci = {};
  ci.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
  ci.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
  ci.primitiveRestartEnable = VK_FALSE;
  return &ci;
}

}  // namespace Vulkan
}  // namespace GfxDriver
