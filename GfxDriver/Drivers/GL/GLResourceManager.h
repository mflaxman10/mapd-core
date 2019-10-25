#pragma once

#include <string>
#include <vector>

// @TODO(se/scb) thin this out, too many deps!
#include "GfxDriver/Drivers/GL/OpenGLContext.h"
#include "GfxDriver/Drivers/GL/Resources/GLFramebuffer.h"
#include "GfxDriver/Drivers/GL/Resources/GLIndexBuffer.h"
#include "GfxDriver/Drivers/GL/Resources/GLIndirectDrawBuffer.h"
#include "GfxDriver/Drivers/GL/Resources/GLPixelBuffer2d.h"
#include "GfxDriver/Drivers/GL/Resources/GLShader.h"
#include "GfxDriver/Drivers/GL/Resources/GLShaderStorageBuffer.h"
#include "GfxDriver/Drivers/GL/Resources/GLTexture2d.h"
#include "GfxDriver/Drivers/GL/Resources/GLTexture2dArray.h"
#include "GfxDriver/Drivers/GL/Resources/GLUniformBuffer.h"
#include "GfxDriver/Drivers/GL/Resources/GLVertexArray.h"
#include "GfxDriver/Drivers/GL/Resources/GLVertexBuffer.h"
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

  Shader* createShader(const std::string& resource_tracking_string,
                       ShaderManager::BuilderShPtrVector& builders) final;

  Shader* cloneShaderFrom(const Shader* src_shader) final;

  Texture2d* createTexture2d(const std::string& resource_tracking_string,
                             uint32_t width,
                             uint32_t height,
                             PixelFormat pixel_format,
                             uint32_t num_samples = 1,
                             TextureSamplerState sampler_state = TextureSamplerState(),
                             const void* pixel_data = nullptr) final;

  Texture2dArray* createTexture2dArray(
      const std::string& resource_tracking_string,
      uint32_t width,
      uint32_t height,
      uint32_t depth,
      PixelFormat pixel_format,
      uint32_t num_samples = 1,
      TextureSamplerState sampler_state = TextureSamplerState()) final;

  Framebuffer* createFramebuffer(const std::string& resource_tracking_string,
                                 AttachmentManager& attachment_mgr) final;

  Buffer* createIndexBuffer(
      const std::string& resource_tracking_string,
      GLIndexBuffer::IndexType index_type = GLIndexBuffer::IndexType::kUnsignedInt,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) final;

  Buffer* createIndexBuffer(
      const std::string& resource_tracking_string,
      uint64_t num_bytes,
      GLIndexBuffer::IndexType index_type = GLIndexBuffer::IndexType::kUnsignedInt,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) final;

  Buffer* createIndexBuffer(
      const std::string& resource_tracking_string,
      const std::vector<uint16_t>& items,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) final;

  Buffer* createIndexBuffer(
      const std::string& resource_tracking_string,
      const std::vector<uint32_t>& items,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) final;

  Buffer* createIndirectDrawVertexBuffer(
      const std::string& resource_tracking_string,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) final;

  Buffer* createIndirectDrawVertexBuffer(
      const std::string& resource_tracking_string,
      uint64_t num_bytes,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) final;

  Buffer* createIndirectDrawVertexBuffer(
      const std::string& resource_tracking_string,
      const std::vector<IndirectDrawVertexData>& items,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) final;

  Buffer* createIndirectDrawIndexBuffer(
      const std::string& resource_tracking_string,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) final;

  Buffer* createIndirectDrawIndexBuffer(
      const std::string& resource_tracking_string,
      uint64_t num_bytes,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) final;

  Buffer* createIndirectDrawIndexBuffer(
      const std::string& resource_tracking_string,
      const std::vector<IndirectDrawIndexData>& items,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) final;

  Buffer* createVertexBuffer(
      const std::string& resource_tracking_string,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) final;

  Buffer* createVertexBuffer(
      const std::string& resource_tracking_string,
      uint64_t num_bytes,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kStatic) final;

  // See note in GLPixelBuffer2d.h about future refactoring into a general Staging
  // resource
  Buffer* createPixelBuffer(
      const std::string& resource_tracking_string,
      uint32_t width,
      uint32_t height,
      PixelFormat pixel_format,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic) final;

  Buffer* createPixelBuffer(
      const std::string& resource_tracking_string,
      uint32_t width,
      uint32_t height,
      PixelFormat pixel_format,
      void* pixel_data,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic) final;

  Buffer* createUniformBuffer(
      const std::string& resource_tracking_string,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic) final;

  Buffer* createUniformBuffer(
      const std::string& resource_tracking_string,
      uint64_t num_bytes,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic) final;

  Buffer* createShaderStorageBuffer(
      const std::string& resource_tracking_string,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic) final;

  Buffer* createShaderStorageBuffer(
      const std::string& resource_tracking_string,
      uint64_t num_bytes,
      BufferAccessType access_type = BufferAccessType::kHostVisible,
      BufferAccessFreq access_freq = BufferAccessFreq::kDynamic) final;

  GLVertexArray* createVertexArray(
      const std::string& resource_tracking_string,
      const Material& material,
      const VboLayoutAttrToShaderAttrMap& vbo_layout_attr_to_shader_attr_map,
      GLIndexBuffer* ibo = nullptr);  // GL ONLY!
  GLVertexArray* createInstancingVertexArray(
      const std::string& resource_tracking_string,
      const Material& material,
      const VboLayoutAttrToShaderAttrMap& instanced_attr_map,
      const VboLayoutAttrToShaderAttrMap& instances_attr_map,
      const uint32_t num_instances_per_attr = 1,
      GLIndexBuffer* instanced_ibo = nullptr);  // GL ONLY!

  void destroyShader(Shader* shader) final;
  void destroyTexture2d(Texture2d* tex) final;
  void destroyTexture2dArray(Texture2dArray* tex_array) final;
  void destroyFramebuffer(Framebuffer* framebuffer) final;
  void destroyUniformBuffer(Buffer* buffer) final;
  void destroyShaderStorageBuffer(Buffer* buffer) final;
  void destroyVertexBuffer(Buffer* buffer) final;
  void destroyIndexBuffer(Buffer* buffer) final;
  void destroyIndirectDrawVertexBuffer(Buffer* buffer) final;
  void destroyIndirectDrawIndexBuffer(Buffer* buffer) final;
  void destroyPixelBuffer(Buffer* buffer) final;

  void destroyVertexArray(GLVertexArray* vao);  // GL ONLY!

  // resource owner factories
  PrimitiveAssemblyUqPtr createPrimitiveAssembly(
      const std::string& resource_tracking_string,
      const Material& material,
      const VboLayoutAttrToShaderAttrMap& vbo_layout_attr_to_shader_attr_map,
      Buffer* ibo = nullptr) const final;
  PrimitiveAssemblyUqPtr createPrimitiveAssembly(
      const std::string& resource_tracking_string,
      const Material& material,
      const VboLayoutAttrToShaderAttrMap& instanced_attr_map,
      const VboLayoutAttrToShaderAttrMap& instances_attr_map,
      const uint32_t num_instances_per_attr = 1,
      Buffer* instanced_ibo = nullptr) const final;
  MaterialUqPtr createMaterial(const std::string& resource_tracking_string,
                               ShaderManager::BuilderShPtrVector& builders) const final;
  MaterialUqPtr cloneMaterial(const Material& material_to_clone) const final;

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
