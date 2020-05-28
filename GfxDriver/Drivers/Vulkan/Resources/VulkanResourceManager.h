#pragma once

#include "GfxDriver/Resources/ResourceManager.h"

#include "GfxDriver/Pipeline/Material.h"

namespace gfx {

class VulkanResourceManager : public ResourceManager {
 public:
  explicit VulkanResourceManager(const DeviceContext& device_ctx,
                                 const ShaderManager& shader_mgr);
  VulkanResourceManager() = delete;
  ~VulkanResourceManager() final = default;

  resource_ptr<Shader> createShader(std::string_view resource_tracking_string,
                                    ShaderManager::BuilderShPtrVector& builders) final {
    return nullptr;
  }

  resource_ptr<Shader> cloneShaderFrom(const Shader* src_shader) final { return nullptr; }

  resource_ptr<Texture2d> createTexture2d(
      std::string_view resource_tracking_string,
      uint32_t width,
      uint32_t height,
      PixelFormat pixel_format,
      uint32_t num_samples = 1,
      TextureSamplerState sampler_state = TextureSamplerState(),
      const void* pixel_data = nullptr) final;

  resource_ptr<Texture2dArray> createTexture2dArray(
      std::string_view resource_tracking_string,
      uint32_t width,
      uint32_t height,
      uint32_t depth,
      PixelFormat pixel_format,
      uint32_t num_samples = 1,
      TextureSamplerState sampler_state = TextureSamplerState()) final;

  resource_ptr<ImageView> createImageView(std::string_view resource_tracking_string,
                                          const Texture2d& image,
                                          ImageAspect image_aspect) final;

  resource_ptr<ImageView> createImageView(std::string_view resource_tracking_string,
                                          const Texture2dArray& image_array,
                                          ImageAspect image_aspect) final;

  resource_ptr<ImageSampler> createImageSampler(std::string_view resource_tracking_string,
                                                const Texture2d& image) final;

  resource_ptr<ImageSampler> createImageSampler(std::string_view resource_tracking_string,
                                                const Texture2dArray& image_array) final;

  resource_ptr<Framebuffer> createFramebuffer(std::string_view resource_tracking_string,
                                              AttachmentManager& attachment_mgr,
                                              uint32_t width,
                                              uint32_t height,
                                              uint32_t num_samples) final {
    return nullptr;
  }

  void destroyFramebuffer(resource_ptr<Framebuffer> framebuffer) final {}

  resource_ptr<Buffer> createBaseBuffer(std::string_view resource_tracking_string,
                                        BufferType buffer_type,
                                        BufferAccessType access_type,
                                        BufferAccessFreq access_freq);
  resource_ptr<Buffer> createBaseBuffer(std::string_view resource_tracking_string,
                                        BufferType buffer_type,
                                        uint64_t num_bytes,
                                        BufferAccessType access_type,
                                        BufferAccessFreq access_freq);

  resource_ptr<Pipeline> createPipeline(
      std::string_view resource_tracking_string,
      const PipelineDescriptor* pipeline_descriptor,
      const Material* material,
      const PrimitiveAssembly* primitive_assembly,
      const IndirectDrawVertexBuffer* indirect_draw_vertex_buffer,
      const IndirectDrawIndexBuffer* indirect_draw_index_buffer) {
    return nullptr;
  }

  PrimitiveAssemblyUqPtr createPrimitiveAssembly(
      std::string_view resource_tracking_string,
      const Material& material,
      const VboLayoutAttrToShaderAttrMap& vbo_layout_attr_to_shader_attr_map,
      IndexBuffer* ibo = nullptr) const final;
  PrimitiveAssemblyUqPtr createPrimitiveAssembly(
      std::string_view resource_tracking_string,
      const Material& material,
      const VboLayoutAttrToShaderAttrMap& instanced_attr_map,
      const VboLayoutAttrToShaderAttrMap& instances_attr_map,
      const uint32_t num_instances_per_attr = 1,
      IndexBuffer* instanced_ibo = nullptr) const final;

  MaterialUqPtr createMaterial(std::string_view resource_tracking_string,
                               ShaderManager::BuilderShPtrVector& builders) const final {
    return nullptr;
  }
  MaterialUqPtr cloneMaterial(const Material& material_to_clone) const final {
    return nullptr;
  };
};

}  // namespace gfx
