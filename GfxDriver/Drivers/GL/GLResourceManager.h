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

#include <GfxDriver/ResourceManager.h>

#include <string>
#include <vector>

namespace GfxDriver {
namespace GL {

class GLResourceManager : public ResourceManager {
 public:
  GLResourceManager(const DeviceContext& device, const ShaderManager& shaderManager);
  ~GLResourceManager() override;

  // TODO(scb): Due to the way SymbolMark manages its shaders, GLShader MUST
  // be a shared_ptr for now.
  GLShaderShPtr createShader(ShaderManager::SharedBuilderVector& builders);

  GLShaderShPtr cloneShader(GLShader& src, const DeviceContext& targetDevice);

  GLTexture2d* createTexture2d(const std::string& resourceTrackingString,
                               uint32_t width,
                               uint32_t height,
                               PixelFormat pixelFormat,
                               uint32_t numSamples = 1,
                               TextureSamplerState samplerState = TextureSamplerState(),
                               const void* pixelData = nullptr);

  GLTexture2dArray* createTexture2dArray(
      const std::string& resourceTrackingString,
      uint32_t width,
      uint32_t height,
      uint32_t depth,
      PixelFormat pixelFormat,
      uint32_t numSamples = 1,
      TextureSamplerState samplerState = TextureSamplerState());

  GLFramebufferShPtr createFramebuffer(const GLFramebufferAttachmentMap& attachments);

  GLIndexBufferShPtr createIndexBuffer(
      GLIndexBuffer::IndexType indexType = GLIndexBuffer::IndexType::UNSIGNED_INT,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic);

  GLIndexBufferShPtr createIndexBuffer(
      uint64_t numBytes,
      GLIndexBuffer::IndexType indexType = GLIndexBuffer::IndexType::UNSIGNED_INT,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic);

  GLIndexBufferShPtr createIndexBuffer(
      const std::vector<uint16_t>& items,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic);

  GLIndexBufferShPtr createIndexBuffer(
      const std::vector<uint32_t>& items,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic);

  GLIndirectDrawVertexBufferShPtr createIndirectDrawVertexBuffer(
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic);

  GLIndirectDrawVertexBufferShPtr createIndirectDrawVertexBuffer(
      uint64_t numBytes,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic);

  GLIndirectDrawVertexBufferShPtr createIndirectDrawVertexBuffer(
      const std::vector<IndirectDrawVertexData>& items,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic);

  GLIndirectDrawIndexBufferShPtr createIndirectDrawIndexBuffer(
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic);

  GLIndirectDrawIndexBufferShPtr createIndirectDrawIndexBuffer(
      uint64_t numBytes,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic);

  GLIndirectDrawIndexBufferShPtr createIndirectDrawIndexBuffer(
      const std::vector<IndirectDrawIndexData>& items,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic);

  GLVertexBufferShPtr createVertexBuffer(
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic);
  GLVertexBufferShPtr createVertexBuffer(
      uint64_t numBytes,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kStatic);

  // See note in GLPixelBuffer2d.h about future refactoring into a general Staging
  // resource
  GLPixelBuffer2dShPtr createReadPixelBuffer2d(
      uint32_t width,
      uint32_t height,
      PixelFormat pixelFormat,
      BufferAccessFreq accessFreq = BufferAccessFreq::kDynamic);

  GLPixelBuffer2dShPtr createReadPixelBuffer2d(
      uint32_t width,
      uint32_t height,
      PixelFormat pixelFormat,
      void* pixelData,
      BufferAccessFreq accessFreq = BufferAccessFreq::kDynamic);

  GLUniformBufferShPtr createUniformBuffer(
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kDynamic);

  GLUniformBufferShPtr createUniformBuffer(
      uint64_t numBytes,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kDynamic);

  GLShaderStorageBufferShPtr createShaderStorageBuffer(
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kDynamic);

  GLShaderStorageBufferShPtr createShaderStorageBuffer(
      uint64_t numBytes,
      BufferAccessType accessType = BufferAccessType::kHostVisible,
      BufferAccessFreq accessFreq = BufferAccessFreq::kDynamic);

  GLVertexArrayShPtr createVertexArray();
  GLVertexArrayShPtr createVertexArray(
      const VboAttrToShaderAttrMap& vboAttrToShaderAttrMap,
      const GLIndexBufferShPtr& iboPtr = nullptr);
  GLVertexArrayShPtr createVertexArray(
      const VboLayoutAttrToShaderAttrMap& vboLayoutAttrToShaderAttrMap,
      const GLIndexBufferShPtr& iboPtr = nullptr);

  GLVertexArrayShPtr createInstancingVertexArray(
      const VboLayoutAttrToShaderAttrMap& instancedAttrMap,
      const VboLayoutAttrToShaderAttrMap& instancesAttrMap,
      const uint32_t numInstancesPerAttr = 1,
      const GLIndexBufferShPtr& instancedIboPtr = nullptr);

  void destroyTexture2d(GLTexture2d* texPtr);
  void destroyTexture2dArray(GLTexture2dArray* texArrayPtr);

  const GLResourceShPtr getSharedResourcePtr(const GLResource* rsrc) const;
  GLResourceShPtr getSharedResourcePtr(const GLResource* rsrc);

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
  // GLResource* too.
  std::vector<GLResourceWkPtr> _glResourcesOLD;
  ResourceId _currRsrcIdOLD;

  void _addGLResourceOLD(GLResourceShPtr glResource);

  std::vector<GLResourceUqPtr> _glResources;
  std::vector<ResourceId> _freeRsrcIds;

  GLResource* _addGLResource(GLResourceUqPtr&& glResource,
                             const std::string& resourceTrackingString);
  void _removeGLResource(GLResource* glResource, GLResourceType resourceType);

  friend class OpenGLContext;
};

}  // namespace GL
}  // namespace GfxDriver

#endif  // GFXDRIVER_GL_GLRESOURCEMANAGER_H_
