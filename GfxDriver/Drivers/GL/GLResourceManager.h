#pragma once

#include <string>
#include <vector>

#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Drivers/GL/Resources/GLFramebuffer.h"
#include "GfxDriver/Drivers/GL/Resources/GLPixelBuffer2d.h"
#include "GfxDriver/Drivers/GL/Resources/GLShader.h"
#include "GfxDriver/Drivers/GL/Resources/GLTexture2d.h"
#include "GfxDriver/Drivers/GL/Resources/GLTexture2dArray.h"
#include "GfxDriver/Drivers/GL/Resources/GLVertexArray.h"
#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "GfxDriver/Drivers/GL/Types.h"
#include "GfxDriver/Resources/ResourceManager.h"

namespace GfxDriver {
namespace GL {

class GLResourceManager : public ResourceManager {
 public:
  explicit GLResourceManager(const DeviceContext& device_ctx,
                             const ShaderManager& shader_mgr);
  ~GLResourceManager() final;

  resource_ptr<Shader> createShader(const std::string& resource_tracking_string,
                                    ShaderManager::BuilderShPtrVector& builders) final;

  resource_ptr<Shader> cloneShaderFrom(const Shader* src_shader) final;

  resource_ptr<Texture2d> createTexture2d(
      const std::string& resource_tracking_string,
      uint32_t width,
      uint32_t height,
      PixelFormat pixel_format,
      uint32_t num_samples = 1,
      TextureSamplerState sampler_state = TextureSamplerState(),
      const void* pixel_data = nullptr) final;

  resource_ptr<Texture2dArray> createTexture2dArray(
      const std::string& resource_tracking_string,
      uint32_t width,
      uint32_t height,
      uint32_t depth,
      PixelFormat pixel_format,
      uint32_t num_samples = 1,
      TextureSamplerState sampler_state = TextureSamplerState()) final;

  resource_ptr<Framebuffer> createFramebuffer(const std::string& resource_tracking_string,
                                              AttachmentManager& attachment_mgr) final;

  resource_ptr<GLVertexArray> createVertexArray(
      const std::string& resource_tracking_string,
      const Material& material,
      const VboLayoutAttrToShaderAttrMap& vbo_layout_attr_to_shader_attr_map,
      IndexBuffer* ibo = nullptr);  // GL ONLY!
  resource_ptr<GLVertexArray> createInstancingVertexArray(
      const std::string& resource_tracking_string,
      const Material& material,
      const VboLayoutAttrToShaderAttrMap& instanced_attr_map,
      const VboLayoutAttrToShaderAttrMap& instances_attr_map,
      const uint32_t num_instances_per_attr = 1,
      IndexBuffer* instanced_ibo = nullptr);  // GL ONLY!

  void destroyShader(resource_ptr<Shader> shader) final;
  void destroyTexture2d(resource_ptr<Texture2d> tex) final;
  void destroyTexture2dArray(resource_ptr<Texture2dArray> tex_array) final;
  void destroyFramebuffer(resource_ptr<Framebuffer> framebuffer) final;
  void destroyVertexArray(resource_ptr<GLVertexArray> vao);  // GL ONLY!

  // base buffer
  resource_ptr<Buffer> createBaseBuffer(const std::string& resource_tracking_string,
                                        BufferType buffer_type,
                                        BufferAccessType access_type,
                                        BufferAccessFreq access_freq) final;
  resource_ptr<Buffer> createBaseBuffer(const std::string& resource_tracking_string,
                                        BufferType buffer_type,
                                        uint64_t num_bytes,
                                        BufferAccessType access_type,
                                        BufferAccessFreq access_freq) final;
  void destroyBaseBuffer(resource_ptr<Buffer> buffer) final;

  // resource owner factories
  PrimitiveAssemblyUqPtr createPrimitiveAssembly(
      const std::string& resource_tracking_string,
      const Material& material,
      const VboLayoutAttrToShaderAttrMap& vbo_layout_attr_to_shader_attr_map,
      IndexBuffer* ibo = nullptr) const final;
  PrimitiveAssemblyUqPtr createPrimitiveAssembly(
      const std::string& resource_tracking_string,
      const Material& material,
      const VboLayoutAttrToShaderAttrMap& instanced_attr_map,
      const VboLayoutAttrToShaderAttrMap& instances_attr_map,
      const uint32_t num_instances_per_attr = 1,
      IndexBuffer* instanced_ibo = nullptr) const final;
  MaterialUqPtr createMaterial(const std::string& resource_tracking_string,
                               ShaderManager::BuilderShPtrVector& builders) const final;
  MaterialUqPtr cloneMaterial(const Material& material_to_clone) const final;

  const Stats getStats() const final;

  GLResourceManager() = delete;
  GLResourceManager(const GLResourceManager&) = delete;
  GLResourceManager& operator=(const GLResourceManager&) = delete;

 private:
  /**
   * Cleans up all resources. This will be called during destruction of the renderer
   * or the resource manager
   */
  void _cleanupResources();

  // TODO(croot): Perhaps improve when weak ptrs are purged?
  // Right now a purge is performed every time a new resource is
  // created. Perhaps the renderer can do it when idle?
  // Or possibly every nth render call?

  // TODO(croot): improve the data structure used here. May want to separate
  // byte resource types for easier lookups. May want to add a name to resources
  // too for an additional level of categorization.
  // Ideally this data structure should be good about doing a lookup by
  // Resource* too.
  std::vector<ResourceUqPtr> resources_;
  std::vector<ResourceId> free_rsrc_ids_;

  Resource* addResource(ResourceUqPtr&& resource,
                        const std::string& resource_tracking_string);
  void removeResource(Resource* resource, ResourceType resourceType);

  friend class OpenGLContext;
};

}  // namespace GL
}  // namespace GfxDriver
