#ifndef GFXDRIVER_GL_GLRESOURCEMANAGER_H_
#define GFXDRIVER_GL_GLRESOURCEMANAGER_H_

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

#include "../../ShaderCompiler/ShaderManager.h"
#include "../../ShaderCompiler/Types.h"

#include <string>
#include <vector>

namespace GfxDriver {
namespace GL {

class GLResourceManager {
 public:
  explicit GLResourceManager(const DeviceContext& device,
                             const ShaderManager& shaderManager);
  ~GLResourceManager();

  const ShaderManager& getShaderManager() const;

  // TODO(scb): Due to the way SymbolMark manages its shaders, GLShader MUST
  // be a shared_ptr for now.
  GLShaderShPtr createShader(ShaderManager::SharedBuilderVector& builders);

  // Non-builder path. Still used by compositors and accum extents
  GLShaderShPtr createShader(const std::string& vertexShaderSrc,
                             const std::string& fragmentShaderSrc,
                             const std::string& geometryShaderSrc = "");

  GLShaderShPtr cloneShader(GLShader& src, const DeviceContext& targetDevice);

  GLTexture2d* createTexture2d(
      const std::string& resourceTrackingString,
      uint32_t width,
      uint32_t height,
      gl::GLenum internalFormat,
      gl::GLenum pixelFormat,
      gl::GLenum pixelType,
      uint32_t numSamples = 1,
      const GLTexture2dSampleProps& sampleProps = GLTexture2dSampleProps(),
      const gl::GLvoid* pixelData = nullptr);

  GLTexture2dArray* createTexture2dArray(
      const std::string& resourceTrackingString,
      uint32_t width,
      uint32_t height,
      uint32_t depth,
      gl::GLenum internalFormat,
      uint32_t numSamples = 1,
      const GLTexture2dSampleProps& sampleProps = GLTexture2dSampleProps());

  GLFramebufferShPtr createFramebuffer(const GLFramebufferAttachmentMap& attachments);

  GLIndexBufferShPtr createIndexBuffer(
      GLIndexBuffer::IndexType indexType = GLIndexBuffer::IndexType::UNSIGNED_INT,
      BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
      BufferAccessFreq accessFreq = BufferAccessFreq::STATIC);

  GLIndexBufferShPtr createIndexBuffer(
      uint64_t numBytes,
      GLIndexBuffer::IndexType indexType = GLIndexBuffer::IndexType::UNSIGNED_INT,
      BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
      BufferAccessFreq accessFreq = BufferAccessFreq::STATIC);

  GLIndexBufferShPtr createIndexBuffer(
      const std::vector<uint16_t>& items,
      BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
      BufferAccessFreq accessFreq = BufferAccessFreq::STATIC);

  GLIndexBufferShPtr createIndexBuffer(
      const std::vector<uint32_t>& items,
      BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
      BufferAccessFreq accessFreq = BufferAccessFreq::STATIC);

  GLIndirectDrawVertexBufferShPtr createIndirectDrawVertexBuffer(
      BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
      BufferAccessFreq accessFreq = BufferAccessFreq::STATIC);

  GLIndirectDrawVertexBufferShPtr createIndirectDrawVertexBuffer(
      uint64_t numBytes,
      BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
      BufferAccessFreq accessFreq = BufferAccessFreq::STATIC);

  GLIndirectDrawVertexBufferShPtr createIndirectDrawVertexBuffer(
      const std::vector<IndirectDrawVertexData>& items,
      BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
      BufferAccessFreq accessFreq = BufferAccessFreq::STATIC);

  GLIndirectDrawIndexBufferShPtr createIndirectDrawIndexBuffer(
      BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
      BufferAccessFreq accessFreq = BufferAccessFreq::STATIC);

  GLIndirectDrawIndexBufferShPtr createIndirectDrawIndexBuffer(
      uint64_t numBytes,
      BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
      BufferAccessFreq accessFreq = BufferAccessFreq::STATIC);

  GLIndirectDrawIndexBufferShPtr createIndirectDrawIndexBuffer(
      const std::vector<IndirectDrawIndexData>& items,
      BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
      BufferAccessFreq accessFreq = BufferAccessFreq::STATIC);

  GLVertexBufferShPtr createVertexBuffer(
      BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
      BufferAccessFreq accessFreq = BufferAccessFreq::STATIC);
  GLVertexBufferShPtr createVertexBuffer(
      uint64_t numBytes,
      BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
      BufferAccessFreq accessFreq = BufferAccessFreq::STATIC);

  template <typename T>
  GLVertexBufferShPtr createVertexBuffer(
      const std::vector<T>& data,
      const GLBufferLayoutShPtr& layoutPtr,
      BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
      BufferAccessFreq accessFreq = BufferAccessFreq::STATIC) {
    // TODO(croot): make thread safe?
    GLVertexBufferShPtr rtn(new GLVertexBuffer(_deviceCtx, accessType, accessFreq));
    _addGLResourceOLD(rtn);

    // NOTE: the create call must be done after the resource has been appropriately
    // added

    // TODO(croot): what if the below create() call fails?
    // Should we remove the resource internally?
    rtn->create((void*)&data[0], data.size() * sizeof(T), layoutPtr);

    return rtn;
  }

  // See note in GLPixelBuffer2d.h about future refactoring into a general Staging
  // resource
  GLPixelBuffer2dShPtr createReadPixelBuffer2d(
      uint32_t width,
      uint32_t height,
      gl::GLenum pixelFormat,
      gl::GLenum pixelType,
      BufferAccessFreq accessFreq = BufferAccessFreq::DYNAMIC);

  GLPixelBuffer2dShPtr createReadPixelBuffer2d(
      uint32_t width,
      uint32_t height,
      gl::GLenum pixelFormat,
      gl::GLenum pixelType,
      gl::GLvoid* data,
      BufferAccessFreq accessFreq = BufferAccessFreq::DYNAMIC);

  GLUniformBufferShPtr createUniformBuffer(
      BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
      BufferAccessFreq accessFreq = BufferAccessFreq::DYNAMIC);

  GLUniformBufferShPtr createUniformBuffer(
      uint64_t numBytes,
      BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
      BufferAccessFreq accessFreq = BufferAccessFreq::DYNAMIC);

  GLShaderStorageBufferShPtr createShaderStorageBuffer(
      BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
      BufferAccessFreq accessFreq = BufferAccessFreq::DYNAMIC);

  GLShaderStorageBufferShPtr createShaderStorageBuffer(
      uint64_t numBytes,
      BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
      BufferAccessFreq accessFreq = BufferAccessFreq::DYNAMIC);

  template <typename T>
  GLUniformBufferShPtr createUniformBuffer(
      const std::vector<T>& data,
      const GLShaderBlockLayoutShPtr& shaderBlockLayoutPtr,
      BufferAccessType accessType = BufferAccessType::HOST_VISIBLE,
      BufferAccessFreq accessFreq = BufferAccessFreq::DYNAMIC) {
    // TODO(croot): make thread safe?
    GLUniformBufferShPtr rtn(new GLUniformBuffer(
        _deviceCtx, data, shaderBlockLayoutPtr, accessType, accessFreq));
    _addGLResourceOLD(rtn);

    // NOTE: the create call must be done after the resource has been appropriately
    // added

    // TODO(croot): what if the below create() call fails?
    // Should we remove the resource internally?
    rtn->create((void*)&data[0], data.size() * sizeof(T), shaderBlockLayoutPtr);

    return rtn;
  }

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

  template <typename GLResourceType>
  std::shared_ptr<GLResourceType> getSharedResourceTypePtr(const GLResourceType* rsrc) {
    return std::dynamic_pointer_cast<GLResourceType>(getSharedResourcePtr(rsrc));
  }

  GLResourceManager() = delete;
  GLResourceManager(const GLResourceManager&) = delete;
  GLResourceManager& operator=(const GLResourceManager&) = delete;

 private:
  const DeviceContext& _deviceCtx;
  const ShaderManager& _shaderMgr;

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
