#ifndef RENDERING_GL_GLRESOURCEMANAGER_H_
#define RENDERING_GL_GLRESOURCEMANAGER_H_

#include <string>
#include <vector>
#include "Resources/Enums.h"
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

namespace Rendering {
namespace GL {

class GLResourceManager {
 public:
  ~GLResourceManager();

  Resources::GLShaderShPtr createShader(const std::string& vertexShaderSrc,
                                        const std::string& fragmentShaderSrc,
                                        const std::string& geometryShaderSrc = "");
  Resources::GLTexture2dShPtr createTexture2d(
      uint32_t width,
      uint32_t height,
      gl::GLenum internalFormat,
      gl::GLenum pixelFormat,
      gl::GLenum pixelType,
      uint32_t numSamples = 1,
      const Resources::GLTexture2dSampleProps& sampleProps =
          Resources::GLTexture2dSampleProps(),
      const gl::GLvoid* pixelData = nullptr);

  Resources::GLTexture2dArrayShPtr createTexture2dArray(
      uint32_t width,
      uint32_t height,
      uint32_t depth,
      gl::GLenum internalFormat,
      uint32_t numSamples = 1,
      const Resources::GLTexture2dSampleProps& sampleProps =
          Resources::GLTexture2dSampleProps());

  Resources::GLTexture2dArrayShPtr createTexture2dArray(
      const std::vector<Resources::GLTexture2dShPtr>& initTextures);

  Resources::GLFramebufferShPtr createFramebuffer(
      const Resources::GLFramebufferAttachmentMap& attachments);

  Resources::GLIndexBufferShPtr createIndexBuffer(
      Resources::GLIndexBuffer::IndexType indexType =
          Resources::GLIndexBuffer::IndexType::UNSIGNED_INT,
      Resources::BufferAccessType accessType = Resources::BufferAccessType::HOST_VISIBLE,
      Resources::BufferAccessFreq accessFreq = Resources::BufferAccessFreq::STATIC);

  Resources::GLIndexBufferShPtr createIndexBuffer(
      uint64_t numBytes,
      Resources::GLIndexBuffer::IndexType indexType =
          Resources::GLIndexBuffer::IndexType::UNSIGNED_INT,
      Resources::BufferAccessType accessType = Resources::BufferAccessType::HOST_VISIBLE,
      Resources::BufferAccessFreq accessFreq = Resources::BufferAccessFreq::STATIC);

  Resources::GLIndexBufferShPtr createIndexBuffer(
      const std::vector<uint16_t>& items,
      Resources::BufferAccessType accessType = Resources::BufferAccessType::HOST_VISIBLE,
      Resources::BufferAccessFreq accessFreq = Resources::BufferAccessFreq::STATIC);

  Resources::GLIndexBufferShPtr createIndexBuffer(
      const std::vector<uint32_t>& items,
      Resources::BufferAccessType accessType = Resources::BufferAccessType::HOST_VISIBLE,
      Resources::BufferAccessFreq accessFreq = Resources::BufferAccessFreq::STATIC);

  Resources::GLIndirectDrawVertexBufferShPtr createIndirectDrawVertexBuffer(
      Resources::BufferAccessType accessType = Resources::BufferAccessType::HOST_VISIBLE,
      Resources::BufferAccessFreq accessFreq = Resources::BufferAccessFreq::STATIC);

  Resources::GLIndirectDrawVertexBufferShPtr createIndirectDrawVertexBuffer(
      uint64_t numBytes,
      Resources::BufferAccessType accessType = Resources::BufferAccessType::HOST_VISIBLE,
      Resources::BufferAccessFreq accessFreq = Resources::BufferAccessFreq::STATIC);

  Resources::GLIndirectDrawVertexBufferShPtr createIndirectDrawVertexBuffer(
      const std::vector<Resources::IndirectDrawVertexData>& items,
      Resources::BufferAccessType accessType = Resources::BufferAccessType::HOST_VISIBLE,
      Resources::BufferAccessFreq accessFreq = Resources::BufferAccessFreq::STATIC);

  Resources::GLIndirectDrawIndexBufferShPtr createIndirectDrawIndexBuffer(
      Resources::BufferAccessType accessType = Resources::BufferAccessType::HOST_VISIBLE,
      Resources::BufferAccessFreq accessFreq = Resources::BufferAccessFreq::STATIC);

  Resources::GLIndirectDrawIndexBufferShPtr createIndirectDrawIndexBuffer(
      uint64_t numBytes,
      Resources::BufferAccessType accessType = Resources::BufferAccessType::HOST_VISIBLE,
      Resources::BufferAccessFreq accessFreq = Resources::BufferAccessFreq::STATIC);

  Resources::GLIndirectDrawIndexBufferShPtr createIndirectDrawIndexBuffer(
      const std::vector<Resources::IndirectDrawIndexData>& items,
      Resources::BufferAccessType accessType = Resources::BufferAccessType::HOST_VISIBLE,
      Resources::BufferAccessFreq accessFreq = Resources::BufferAccessFreq::STATIC);

  Resources::GLVertexBufferShPtr createVertexBuffer(
      Resources::BufferAccessType accessType = Resources::BufferAccessType::HOST_VISIBLE,
      Resources::BufferAccessFreq accessFreq = Resources::BufferAccessFreq::STATIC);
  Resources::GLVertexBufferShPtr createVertexBuffer(
      uint64_t numBytes,
      Resources::BufferAccessType accessType = Resources::BufferAccessType::HOST_VISIBLE,
      Resources::BufferAccessFreq accessFreq = Resources::BufferAccessFreq::STATIC);

  template <typename T>
  Resources::GLVertexBufferShPtr createVertexBuffer(
      const std::vector<T>& data,
      const Resources::GLBufferLayoutShPtr& layoutPtr,
      Resources::BufferAccessType accessType = Resources::BufferAccessType::HOST_VISIBLE,
      Resources::BufferAccessFreq accessFreq = Resources::BufferAccessFreq::STATIC) {
    CHECK(!_prntRenderer.expired());

    // TODO(croot): make thread safe?
    Resources::GLVertexBufferShPtr rtn(
        new Resources::GLVertexBuffer(_prntRenderer, accessType, accessFreq));
    _addGLResource(rtn);

    // NOTE: the create call must be done after the resource has been appropriately
    // added

    // TODO(croot): what if the below create() call fails?
    // Should we remove the resource internally?
    rtn->create((void*)&data[0], data.size() * sizeof(T), layoutPtr);

    return rtn;
  }

  // See note in GLPixelBuffer2d.h about future refactoring into a general Staging
  // resource
  Resources::GLPixelBuffer2dShPtr createReadPixelBuffer2d(
      uint32_t width,
      uint32_t height,
      gl::GLenum pixelFormat,
      gl::GLenum pixelType,
      Resources::BufferAccessFreq accessFreq = Resources::BufferAccessFreq::DYNAMIC);

  Resources::GLPixelBuffer2dShPtr createReadPixelBuffer2d(
      uint32_t width,
      uint32_t height,
      gl::GLenum pixelFormat,
      gl::GLenum pixelType,
      gl::GLvoid* data,
      Resources::BufferAccessFreq accessFreq = Resources::BufferAccessFreq::DYNAMIC);

  Resources::GLUniformBufferShPtr createUniformBuffer(
      Resources::BufferAccessType accessType = Resources::BufferAccessType::HOST_VISIBLE,
      Resources::BufferAccessFreq accessFreq = Resources::BufferAccessFreq::DYNAMIC);

  Resources::GLUniformBufferShPtr createUniformBuffer(
      uint64_t numBytes,
      Resources::BufferAccessType accessType = Resources::BufferAccessType::HOST_VISIBLE,
      Resources::BufferAccessFreq accessFreq = Resources::BufferAccessFreq::DYNAMIC);

  Resources::GLShaderStorageBufferShPtr createShaderStorageBuffer(
      Resources::BufferAccessType accessType = Resources::BufferAccessType::HOST_VISIBLE,
      Resources::BufferAccessFreq accessFreq = Resources::BufferAccessFreq::DYNAMIC);

  Resources::GLShaderStorageBufferShPtr createShaderStorageBuffer(
      uint64_t numBytes,
      Resources::BufferAccessType accessType = Resources::BufferAccessType::HOST_VISIBLE,
      Resources::BufferAccessFreq accessFreq = Resources::BufferAccessFreq::DYNAMIC);

  template <typename T>
  Resources::GLUniformBufferShPtr createUniformBuffer(
      const std::vector<T>& data,
      const Resources::GLShaderBlockLayoutShPtr& shaderBlockLayoutPtr,
      Resources::BufferAccessType accessType = Resources::BufferAccessType::HOST_VISIBLE,
      Resources::BufferAccessFreq accessFreq = Resources::BufferAccessFreq::DYNAMIC) {
    CHECK(!_prntRenderer.expired());

    // TODO(croot): make thread safe?
    Resources::GLUniformBufferShPtr rtn(new Resources::GLUniformBuffer(
        _prntRenderer, data, shaderBlockLayoutPtr, accessType, accessFreq));
    _addGLResource(rtn);

    // NOTE: the create call must be done after the resource has been appropriately
    // added

    // TODO(croot): what if the below create() call fails?
    // Should we remove the resource internally?
    rtn->create((void*)&data[0], data.size() * sizeof(T), shaderBlockLayoutPtr);

    return rtn;
  }

  Resources::GLVertexArrayShPtr createVertexArray();
  Resources::GLVertexArrayShPtr createVertexArray(
      const Resources::VboAttrToShaderAttrMap& vboAttrToShaderAttrMap,
      const Resources::GLIndexBufferShPtr& iboPtr = nullptr);
  Resources::GLVertexArrayShPtr createVertexArray(
      const Resources::VboLayoutAttrToShaderAttrMap& vboLayoutAttrToShaderAttrMap,
      const Resources::GLIndexBufferShPtr& iboPtr = nullptr);

  Resources::GLVertexArrayShPtr createInstancingVertexArray(
      const Resources::VboLayoutAttrToShaderAttrMap& instancedAttrMap,
      const Resources::VboLayoutAttrToShaderAttrMap& instancesAttrMap,
      const uint32_t numInstancesPerAttr = 1,
      const Resources::GLIndexBufferShPtr& instancedIboPtr = nullptr);

  const Resources::GLResourceShPtr getSharedResourcePtr(
      const Resources::GLResource* rsrc) const;
  Resources::GLResourceShPtr getSharedResourcePtr(const Resources::GLResource* rsrc);

  template <typename GLResourceType>
  std::shared_ptr<GLResourceType> getSharedResourceTypePtr(const GLResourceType* rsrc) {
    return std::dynamic_pointer_cast<GLResourceType>(getSharedResourcePtr(rsrc));
  }

 protected:
  explicit GLResourceManager(const RendererShPtr& prnt);

 private:
  RendererWkPtr _prntRenderer;
  ResourceId _currRsrcId;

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
  std::vector<Resources::GLResourceWkPtr> _glResources;
  void _addGLResource(Resources::GLResourceShPtr glResource);

  friend class ::Rendering::RendererFactory;
  friend class GLRenderer;
};

}  // namespace GL
}  // namespace Rendering

#endif  // RENDERING_GL_GLRESOURCEMANAGER_H_
