#ifndef GFXDRIVER_GL_GLRESOURCEMANAGER_H_
#define GFXDRIVER_GL_GLRESOURCEMANAGER_H_

#include "Resources/GLFramebuffer.h"
#include "Resources/GLIndexBuffer.h"
#include "Resources/GLIndirectDrawBuffer.h"
#include "Resources/GLPixelBuffer2d.h"
#include "Resources/GLShader.h"
#include "Resources/GLShaderStorageBuffer.h"
#include "Resources/GLTexture2d.h"
#include "Resources/GLTexture2dArray.h"
#include "Resources/GLUniformBuffer.h"
#include "Resources/GLVertexArray.h"
#include "Resources/GLVertexBuffer.h"
#include "Resources/Types.h"
#include "Types.h"

#include <GfxDriver/Resources/ResourceManager.h>

#include <string>
#include <vector>

namespace GfxDriver {
namespace GL {

class GLResourceManager : public ResourceManager {
 public:
  explicit GLResourceManager(const DeviceContext& device,
                             const ShaderManager& shaderManager);
  ~GLResourceManager() override;

  // TODO(scb): Due to the way SymbolMark manages its shaders, GLShader MUST
  // be a shared_ptr for now.
  GLShaderShPtr createShader(const std::string& resourceTrackingString,
                             ShaderManager::BuilderShPtrVector& builders) override;

  GLShaderShPtr cloneShader(GLShader& src, const DeviceContext& targetDevice) override;

  Texture2d* createTexture2d(const std::string& resourceTrackingString,
                             uint32_t width,
                             uint32_t height,
                             PixelFormat pixelFormat,
                             uint32_t numSamples = 1,
                             TextureSamplerState samplerState = TextureSamplerState(),
                             const void* pixelData = nullptr) override;

  Texture2dArray* createTexture2dArray(
      const std::string& resourceTrackingString,
      uint32_t width,
      uint32_t height,
      uint32_t depth,
      PixelFormat pixelFormat,
      uint32_t numSamples = 1,
      TextureSamplerState samplerState = TextureSamplerState()) override;

  Framebuffer* createFramebuffer(const std::string& resourceTrackingString,
                                 AttachmentManager& attachmentMgr) override;

  GLIndexBufferShPtr createIndexBuffer(
      GLIndexBuffer::IndexType indexType = GLIndexBuffer::IndexType::UNSIGNED_INT,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) override;

  GLIndexBufferShPtr createIndexBuffer(
      uint64_t numBytes,
      GLIndexBuffer::IndexType indexType = GLIndexBuffer::IndexType::UNSIGNED_INT,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) override;

  GLIndexBufferShPtr createIndexBuffer(
      const std::vector<uint16_t>& items,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) override;

  GLIndexBufferShPtr createIndexBuffer(
      const std::vector<uint32_t>& items,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) override;

  GLIndirectDrawVertexBufferShPtr createIndirectDrawVertexBuffer(
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) override;

  GLIndirectDrawVertexBufferShPtr createIndirectDrawVertexBuffer(
      uint64_t numBytes,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) override;

  GLIndirectDrawVertexBufferShPtr createIndirectDrawVertexBuffer(
      const std::vector<IndirectDrawVertexData>& items,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) override;

  GLIndirectDrawIndexBufferShPtr createIndirectDrawIndexBuffer(
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) override;

  GLIndirectDrawIndexBufferShPtr createIndirectDrawIndexBuffer(
      uint64_t numBytes,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) override;

  GLIndirectDrawIndexBufferShPtr createIndirectDrawIndexBuffer(
      const std::vector<IndirectDrawIndexData>& items,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) override;

  GLVertexBufferShPtr createVertexBuffer(
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) override;
  GLVertexBufferShPtr createVertexBuffer(
      uint64_t numBytes,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic) override;

  // See note in GLPixelBuffer2d.h about future refactoring into a general Staging
  // resource
  GLPixelBuffer2dShPtr createReadPixelBuffer2d(
      uint32_t width,
      uint32_t height,
      PixelFormat pixelFormat,
      BufferAccessFreq accessFreq = BufferAccessFreq::kDynamic) override;

  GLPixelBuffer2dShPtr createReadPixelBuffer2d(
      uint32_t width,
      uint32_t height,
      PixelFormat pixelFormat,
      void* pixelData,
      BufferAccessFreq accessFreq = BufferAccessFreq::kDynamic) override;

  GLUniformBufferShPtr createUniformBuffer(
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kDynamic) override;

  GLUniformBufferShPtr createUniformBuffer(
      uint64_t numBytes,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kDynamic) override;

  GLShaderStorageBufferShPtr createShaderStorageBuffer(
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kDynamic) override;

  GLShaderStorageBufferShPtr createShaderStorageBuffer(
      uint64_t numBytes,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kDynamic) override;

  GLVertexArray* createVertexArray(
      const std::string& resourceTrackingString,
      const VboLayoutAttrToShaderAttrMap& vboLayoutAttrToShaderAttrMap,
      const GLIndexBufferShPtr& iboPtr = nullptr);  // GL ONLY!
  GLVertexArray* createInstancingVertexArray(
      const std::string& resourceTrackingString,
      const VboLayoutAttrToShaderAttrMap& instancedAttrMap,
      const VboLayoutAttrToShaderAttrMap& instancesAttrMap,
      const uint32_t numInstancesPerAttr = 1,
      const GLIndexBufferShPtr& instancedIboPtr = nullptr);  // GL ONLY!

  void destroyTexture2d(Texture2d* texPtr) override;
  void destroyTexture2dArray(Texture2dArray* texArrayPtr) override;
  void destroyFramebuffer(Framebuffer* framebufferPtr) override;
  void destroyVertexArray(GLVertexArray* vaoPtr);  // GL ONLY!

  const ResourceShPtr getSharedResourcePtr(const Resource* rsrc) const;
  ResourceShPtr getSharedResourcePtr(const Resource* rsrc);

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
  std::vector<ResourceWkPtr> _resourcesOLD;
  ResourceId _currRsrcIdOLD;

  void _addResourceOLD(ResourceShPtr resource);

  std::vector<ResourceUqPtr> _resources;
  std::vector<ResourceId> _freeRsrcIds;

  Resource* _addResource(ResourceUqPtr&& resource,
                         const std::string& resourceTrackingString);
  void _removeResource(Resource* resource, ResourceType resourceType);

  friend class OpenGLContext;
};

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_GLRESOURCEMANAGER_H_
