#pragma once

#include "GfxDriver/Resources/ResourceManager.h"

#include "GfxDriver/Pipeline/Material.h"

namespace GfxDriver {

class VulkanResourceManager : public ResourceManager {
 public:
  explicit VulkanResourceManager(const DeviceContext& device_ctx,
                                 const ShaderManager& shader_mgr);
  VulkanResourceManager() = delete;
  ~VulkanResourceManager() final = default;

  resource_ptr<Shader> createShader(const std::string& resource_tracking_string,
                                    ShaderManager::BuilderShPtrVector& builders) final {
    return nullptr;
  }

  resource_ptr<Shader> cloneShaderFrom(const Shader* src_shader) final { return nullptr; }

  resource_ptr<Texture2d> createTexture2d(
      const std::string& resource_tracking_string,
      uint32_t width,
      uint32_t height,
      PixelFormat pixel_format,
      uint32_t num_samples = 1,
      TextureSamplerState sampler_state = TextureSamplerState(),
      const void* pixel_data = nullptr) final {
    return nullptr;
  }

  resource_ptr<Texture2dArray> createTexture2dArray(
      const std::string& resource_tracking_string,
      uint32_t width,
      uint32_t height,
      uint32_t depth,
      PixelFormat pixel_format,
      uint32_t num_samples = 1,
      TextureSamplerState sampler_state = TextureSamplerState()) final {
    return nullptr;
  }

  resource_ptr<Framebuffer> createFramebuffer(const std::string& resource_tracking_string,
                                              AttachmentManager& attachment_mgr) final {
    return nullptr;
  }

  void destroyShader(resource_ptr<Shader> shader) final {}
  void destroyTexture2d(resource_ptr<Texture2d> tex) final {}
  void destroyTexture2dArray(resource_ptr<Texture2dArray> tex_array) final {}
  void destroyFramebuffer(resource_ptr<Framebuffer> framebuffer) final {}

  // base buffer
  resource_ptr<Buffer> createBaseBuffer(
      const std::string& resource_tracking_string,
      BufferType buffer_type,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) {
    return nullptr;
  }
  resource_ptr<Buffer> createBaseBuffer(
      const std::string& resource_tracking_string,
      BufferType buffer_type,
      uint64_t num_bytes,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) {
    return nullptr;
  }
  void destroyBaseBuffer(resource_ptr<Buffer> buffer) {}

  PrimitiveAssemblyUqPtr createPrimitiveAssembly(
      const std::string& resource_tracking_string,
      const Material& material,
      const VboLayoutAttrToShaderAttrMap& vbo_layout_attr_to_shader_attr_map,
      IndexBuffer* ibo = nullptr) const final {
    return nullptr;
  }
  PrimitiveAssemblyUqPtr createPrimitiveAssembly(
      const std::string& resource_tracking_string,
      const Material& material,
      const VboLayoutAttrToShaderAttrMap& instanced_attr_map,
      const VboLayoutAttrToShaderAttrMap& instances_attr_map,
      const uint32_t num_instances_per_attr = 1,
      IndexBuffer* instanced_ibo = nullptr) const final {
    return nullptr;
  }

  MaterialUqPtr createMaterial(const std::string& resource_tracking_string,
                               ShaderManager::BuilderShPtrVector& builders) const final {
    return nullptr;
  }
  MaterialUqPtr cloneMaterial(const Material& material_to_clone) const final {
    return nullptr;
  };

  const Stats getStats() const {
    Stats empty_stats = {};
    return empty_stats;
  };
};

}  // namespace GfxDriver
