#pragma once

#include "GfxDriver/Pipeline/PrimitiveAssembly.h"

#include <vulkan/vulkan.h>

namespace gfx {

class VulkanPrimitiveAssembly : public PrimitiveAssembly {
 public:
  explicit VulkanPrimitiveAssembly(
      const DeviceContext& device_ctx,
      std::string_view resource_tracking_string,
      const PrimitiveTopology topology,
      const Material& material,
      const VboLayoutAttrToShaderAttrMap& vbo_layout_attr_to_shader_attr_map,
      const IndexBuffer* ibo);
  explicit VulkanPrimitiveAssembly(const DeviceContext& device_ctx,
                                   std::string_view resource_tracking_string,
                                   const PrimitiveTopology topology,
                                   const Material& material,
                                   const VboLayoutAttrToShaderAttrMap& instanced_attr_map,
                                   const VboLayoutAttrToShaderAttrMap& instances_attr_map,
                                   const uint32_t num_instances_per_attr,
                                   const IndexBuffer* instanced_ibo);
  VulkanPrimitiveAssembly() = delete;
  ~VulkanPrimitiveAssembly();

  uint32_t numVertices() const final;
  uint32_t numIndices() const final;
  uint32_t numInstances() const final;
  bool isDirty() const final;
  void markDirty() final;

  const VkPipelineVertexInputStateCreateInfo* getPipelineVertexInputStateCI() const {
    return &vertex_input_state_ci_;
  }

  const VkPipelineInputAssemblyStateCreateInfo* getPipelineInputAssemblyStateCI() const {
    return &input_assembly_state_ci_;
  };

 protected:
  void init(const Material& material,
            const VboLayoutAttrToShaderAttrMap& vbo_layout_attr_to_shader_attr_map,
            const IndexBuffer* ibo);
  void shutdown();

 private:
  VkPipelineVertexInputStateCreateInfo vertex_input_state_ci_;
  VkPipelineInputAssemblyStateCreateInfo input_assembly_state_ci_;
  std::vector<VkVertexInputAttributeDescription> attribute_descriptions_;
  VkVertexInputBindingDescription binding_description_;

  uint32_t one_vertex_count_to_rule_them_all_;
  uint32_t one_index_count_to_rule_them_all_;
};

}  // namespace gfx
