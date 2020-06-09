#pragma once

#include "GfxDriver/Pipeline/Material.h"

#include <vulkan/vulkan.h>

#include "GfxDriver/Drivers/Vulkan/Resources/VulkanShaderModule.h"
#include "GfxDriver/ShaderCompiler/ShaderManager.h"

namespace gfx {

class VulkanMaterial : public Material {
 public:
  explicit VulkanMaterial(const DeviceContext& device_ctx,
                          std::string_view resource_tracking_string,
                          ShaderCacheShPtrVector& caches);
  explicit VulkanMaterial(const DeviceContext& device_ctx,
                          const Material& material_to_clone);
  VulkanMaterial() = delete;
  ~VulkanMaterial();

  void setSamplerAttribute(std::string_view attr_name, const Texture2d& texture) final;
  void setSamplerAttribute(std::string_view attr_name,
                           const Texture2dArray& texture_array) final;
  void setSamplerArrayAttribute(
      std::string_view attr_name,
      const std::vector<resource_ptr<Texture2dArray>>& texture_arrays) final;
  void setImageLoadStoreAttribute(std::string_view attr_name,
                                  const Texture2d& texture) final;
  void setImageLoadStoreAttribute(std::string_view attr_name,
                                  const Texture2dArray& texture_array) final;
  void setImageLoadStoreAttribute(std::string_view attr_name,
                                  const std::vector<Texture2d*>& textures) final;
  void bindShaderStorageBufferToBlock(std::string_view block_name,
                                      const ShaderStorageBuffer* ssbo) final;

  VkShaderModule getShaderModule(ShaderStage shader_stage) const;
  const char* getEntryPoint(ShaderStage shader_stage) const;
  VkDescriptorSetLayout getDescriptorSetLayout() const;

  const std::vector<VkWriteDescriptorSet>& getDescriptorSetWriters() const;
  void clearDescriptorSetWriters();

 private:
  VkDescriptorSetLayout descriptor_set_layout_;
  VkDescriptorPool descriptor_pool_;
  VkDescriptorSet descriptor_set_;

  std::unordered_map<ShaderStage, resource_ptr<VulkanShaderModule>> shader_stage_modules_;

  std::vector<VkWriteDescriptorSet> descriptor_set_writers_;
  std::vector<VkDescriptorBufferInfo> descriptor_set_writer_buffer_infos_;
  std::vector<VkDescriptorImageInfo> descriptor_set_writer_image_infos_;

  void createShaderModules();
  void destroyShaderModules();

  // Vulkan experiments
  void initVulkanStuff();
  void destroyVulkanStuff();

  void addDescriptorSetWriteBuffer(const BufferWrapper* buffer, int binding);
  void addDescriptorSetWriteImage(const Texture2d& image,
                                  int binding,
                                  bool as_storage_image);
};

}  // namespace gfx
