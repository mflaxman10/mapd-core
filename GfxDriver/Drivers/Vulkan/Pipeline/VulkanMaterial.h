#pragma once

#include "GfxDriver/Pipeline/Material.h"

#include <vulkan/vulkan.h>

#include <deque>
#include <vector>

#include "GfxDriver/ShaderCompiler/ShaderManager.h"

namespace gfx {

class VulkanShaderModule;

class VulkanMaterial : public Material {
 public:
  using ShaderModuleMap =
      std::unordered_map<ShaderStage, resource_ptr<VulkanShaderModule>>;

  explicit VulkanMaterial(const DeviceContext& device_ctx,
                          std::string_view resource_tracking_string,
                          ShaderCacheShPtrVector& shader_caches);
  explicit VulkanMaterial(const DeviceContext& device_ctx,
                          const Material& material_to_clone);
  VulkanMaterial() = delete;
  ~VulkanMaterial();

  //
  // Material
  //
  void clearResourceBindingCache() final;
  void updateDescriptorSets() final;

  void setSamplerAttribute(std::string_view attr_name, const Texture2d& texture) final;
  void setSamplerAttribute(std::string_view attr_name,
                           const Texture2dArray& texture_array) final;
  void setSamplerArrayAttribute(
      std::string_view attr_name,
      const std::vector<resource_ptr<Texture2d>>& textures) final;
  void setSamplerArrayAttribute(
      std::string_view attr_name,
      const std::vector<resource_ptr<Texture2dArray>>& texture_arrays) final;
  void setImageLoadStoreAttribute(std::string_view attr_name,
                                  const Texture2d& texture) final;
  void setImageLoadStoreAttribute(std::string_view attr_name,
                                  const Texture2dArray& texture_array) final;
  void bindShaderStorageBufferToBlock(std::string_view block_name,
                                      const ShaderStorageBuffer* ssbo) final;
  void bindExternalUniformBufferToBlock(std::string_view block_name,
                                        const UniformBuffer* ubo) final;

  //
  // VulkanMaterial
  //

  VkShaderModule getShaderModule(ShaderStage shader_stage) const;
  const ShaderModuleMap& getShaderModuleMap() const;
  const char* getEntryPoint(ShaderStage shader_stage) const;
  bool hasFragmentShaderOutputLocation(int location) const;
  VkDescriptorSetLayout getDescriptorSetLayout() const;

  const std::vector<VkWriteDescriptorSet>& getDescriptorSetWriters() const;
  void clearDescriptorSetWriters();

  VkDescriptorSet getDescriptorSet() const;

  // @TODO(scb) better name? deliberately not making virtual with GL version
  // no unbind equivalent needed
  // call once to add descriptor writes for UBOs
  void bindLocalUniformBuffers();

 private:
  VkDescriptorSetLayout descriptor_set_layout_;
  VkDescriptorPool descriptor_pool_;
  VkDescriptorSet descriptor_set_;

  ShaderModuleMap shader_stage_modules_;

  std::vector<VkWriteDescriptorSet> descriptor_set_writers_;
  std::deque<VkDescriptorBufferInfo> descriptor_set_writer_buffer_infos_;
  std::deque<VkDescriptorImageInfo> descriptor_set_writer_image_infos_;
#ifndef NDEBUG
  std::set<std::string_view> external_uniform_buffers_bound_;
#endif

  void createShaderModules();
  void destroyShaderModules();

  // layout, pool, and set
  void createDescriptorResources();
  void destroyDescriptorResources();

  void addDescriptorSetWriteForBuffer(const BufferWrapper* buffer, int binding);
  void addDescriptorSetWriteForImage(VkImageView image_view,
                                     VkSampler sampler,
                                     uint32_t binding,
                                     bool as_storage_image);
  void addDescriptorSetWriteForTexture2dVector(
      const std::vector<resource_ptr<Texture2d>>& textures,
      uint32_t binding,
      bool as_storage_image);
  void addDescriptorSetWriteForTexture2dArrayVector(
      const std::vector<resource_ptr<Texture2dArray>>& texture_arrays,
      uint32_t binding,
      bool as_storage_image);
};

}  // namespace gfx
