#pragma once

#include <string>
#include <vector>

#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Drivers/GL/Resources/GLFramebuffer.h"
#include "GfxDriver/Drivers/GL/Resources/GLPixelBuffer2d.h"
#include "GfxDriver/Drivers/GL/Resources/GLShaderProgram.h"
#include "GfxDriver/Drivers/GL/Resources/GLTexture2d.h"
#include "GfxDriver/Drivers/GL/Resources/GLTexture2dArray.h"
#include "GfxDriver/Drivers/GL/Resources/GLVertexArray.h"
#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "GfxDriver/Drivers/GL/Types.h"
#include "GfxDriver/Resources/ResourceManager.h"

namespace gfx {
namespace GL {

class GLResourceManager : public ResourceManager {
 public:
  explicit GLResourceManager(const DeviceContext& device_ctx,
                             const ShaderManager& shader_mgr);
  ~GLResourceManager() final;

  resource_ptr<GLShaderProgram> createShaderProgram(
      std::string_view resource_tracking_string,
      ShaderCacheShPtrVector& caches);

  resource_ptr<GLShaderProgram> cloneShaderProgramFrom(
      const GLShaderProgram* src_shader_program);

  void destroyShaderProgram(resource_ptr<GLShaderProgram> shader_program);

  resource_ptr<Texture2d> createTexture2d(std::string_view resource_tracking_string,
                                          uint32_t width,
                                          uint32_t height,
                                          PixelFormat pixel_format,
                                          uint32_t num_samples,
                                          ImageUsageBits usage_bits,
                                          TextureSamplerState sampler_state,
                                          const void* pixel_data = nullptr) final;

  resource_ptr<Texture2dArray> createTexture2dArray(
      std::string_view resource_tracking_string,
      uint32_t width,
      uint32_t height,
      uint32_t depth,
      PixelFormat pixel_format,
      uint32_t num_samples,
      ImageUsageBits usage_bits,
      TextureSamplerState sampler_state) final;

  resource_ptr<RenderPass> createRenderPass(
      std::string_view resource_tracking_string,
      const Framebuffer::Layout& framebuffer_layout,
      RenderPass::ClearBits clear_bits,
      ImageLayout initial_layout,
      ImageLayout final_layout,
      const std::vector<SubpassDescriptor>& subpass_descriptors,
      const AttachmentToImageLayoutMap& unused_attachment_layouts) final;

  resource_ptr<Framebuffer> createFramebuffer(std::string_view resource_tracking_string,
                                              const RenderPass& render_pass,
                                              AttachmentManager& attachment_mgr,
                                              uint32_t width,
                                              uint32_t height,
                                              uint32_t num_samples) final;

  resource_ptr<GLVertexArray> createVertexArray(
      std::string_view resource_tracking_string,
      const Material& material,
      const PrimitiveAssemblyAttrInfo& attr_info,
      const IndexBuffer* ibo = nullptr);  // GL ONLY!
  resource_ptr<GLVertexArray> createInstancingVertexArray(
      std::string_view resource_tracking_string,
      const Material& material,
      const PrimitiveAssemblyAttrInfo& instanced_attr_info,
      const PrimitiveAssemblyAttrInfo& instances_attr_info,
      const uint32_t num_instances_per_attr = 1,
      const IndexBuffer* instanced_ibo = nullptr);  // GL ONLY!

  void destroyFramebuffer(resource_ptr<Framebuffer> framebuffer) final;
  void destroyVertexArray(resource_ptr<GLVertexArray> vao);  // GL ONLY!

  resource_ptr<Buffer> createBaseBuffer(std::string_view resource_tracking_string,
                                        const BufferCreateInfo& create_info) final;

  BufferWrapperUqPtr createPixelBuffer(std::string_view resource_tracking_string,
                                       uint32_t width,
                                       uint32_t height,
                                       PixelFormat pixel_format) final;

  BufferWrapperUqPtr createPixelBuffer(std::string_view resource_tracking_string,
                                       uint32_t width,
                                       uint32_t height,
                                       PixelFormat pixel_format,
                                       void* pixel_data) final;

  resource_ptr<Pipeline> createPipeline(
      std::string_view resource_tracking_string,
      const PipelineDescriptor* pipeline_descriptor,
      const Material* material,
      const PrimitiveAssembly* primitive_assembly) final;

  resource_ptr<Pipeline> createComputePipeline(std::string_view resource_tracking_string,
                                               const Material* material) final;

  // pipeline component factories
  PrimitiveAssemblyUqPtr createPrimitiveAssembly(
      std::string_view resource_tracking_string,
      const PrimitiveTopology topology,
      const Material& material,
      const PrimitiveAssemblyAttrInfo& attr_info,
      const IndexBuffer* ibo = nullptr) const final;
  PrimitiveAssemblyUqPtr createPrimitiveAssembly(
      std::string_view resource_tracking_string,
      const PrimitiveTopology topology,
      const Material& material,
      const PrimitiveAssemblyAttrInfo& instanced_attr_info,
      const PrimitiveAssemblyAttrInfo& instances_attr_info,
      const uint32_t num_instances_per_attr = 1,
      const IndexBuffer* instanced_ibo = nullptr) const final;
  MaterialUqPtr createMaterial(std::string_view resource_tracking_string,
                               ShaderCacheShPtrVector& caches) const final;
  MaterialUqPtr cloneMaterial(const Material& material_to_clone) const final;

  GLResourceManager() = delete;
  GLResourceManager(const GLResourceManager&) = delete;
  GLResourceManager& operator=(const GLResourceManager&) = delete;

  void logImageResourceDetails() final {}

 private:
  HostVisibleBufferWrapperUqPtr convertToHostVisibleBufferImpl(
      BufferWrapperUqPtr source_buffer) final;

  friend class OpenGLContext;
};

}  // namespace GL
}  // namespace gfx
