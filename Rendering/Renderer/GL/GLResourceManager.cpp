#include "GLResourceManager.h"
#include "OpenGLContext.h"
#include "Types.h"

using namespace gl;

namespace Rendering {
namespace GL {

GLResourceManager::GLResourceManager(DeviceContextShPtr prnt)
    : _prntDeviceCtx(), _currRsrcId(0) {
  _prntDeviceCtx = std::dynamic_pointer_cast<OpenGLContext>(prnt);
}

GLResourceManager::~GLResourceManager() {
  _cleanupResources();
}

void GLResourceManager::_cleanupResources() {
  // TODO(croot): make thread safe?
  for (auto& resource : _glResources) {
    if (!resource.expired()) {
      resource.lock()->_cleanupResource();

      // we're deleting the resource manager before the resources
      // themselves have been cleaned up.
      // We to cleanup the resource and invalidate those objects from further use
    }
  }
}

GLShaderShPtr GLResourceManager::createShader(const std::string& vertexShaderSrc,
                                              const std::string& fragmentShaderSrc,
                                              const std::string& geometryShaderSrc) {
  CHECK(!_prntDeviceCtx.expired());

  // TODO(croot): make thread safe?
  GLShaderShPtr rtn(new GLShader(_prntDeviceCtx));
  _addGLResource(rtn);
  rtn->_initResource(vertexShaderSrc, fragmentShaderSrc, geometryShaderSrc);

  return rtn;
}

GLTexture2dShPtr GLResourceManager::createTexture2d(
    uint32_t width,
    uint32_t height,
    GLenum internalFormat,
    GLenum pixelFormat,
    GLenum pixelType,
    uint32_t numSamples,
    const GLTexture2dSampleProps& sampleProps,
    const GLvoid* pixelData) {
  CHECK(!_prntDeviceCtx.expired());

  // TODO(croot): make thread safe?
  GLTexture2dShPtr rtn(new GLTexture2d(_prntDeviceCtx,
                                       width,
                                       height,
                                       internalFormat,
                                       pixelFormat,
                                       pixelType,
                                       numSamples,
                                       sampleProps,
                                       pixelData));
  _addGLResource(rtn);

  return rtn;
}

GLTexture2dArrayShPtr GLResourceManager::createTexture2dArray(
    uint32_t width,
    uint32_t height,
    uint32_t depth,
    GLenum internalFormat,
    uint32_t numSamples,
    const GLTexture2dSampleProps& sampleProps) {
  CHECK(!_prntDeviceCtx.expired());

  // TODO(croot): make thread safe?
  GLTexture2dArrayShPtr rtn(new GLTexture2dArray(
      _prntDeviceCtx, width, height, depth, internalFormat, numSamples, sampleProps));

  return rtn;
}

GLTexture2dArrayShPtr GLResourceManager::createTexture2dArray(
    const std::vector<GLTexture2dShPtr>& initTextures) {
  CHECK(!_prntDeviceCtx.expired());

  // TODO(croot): make thread safe?
  GLTexture2dArrayShPtr rtn(new GLTexture2dArray(_prntDeviceCtx, initTextures));

  return rtn;
}

GLFramebufferShPtr GLResourceManager::createFramebuffer(
    const GLFramebufferAttachmentMap& attachments) {
  CHECK(!_prntDeviceCtx.expired());

  // TODO(croot): make thread safe?
  GLFramebufferShPtr rtn(new GLFramebuffer(_prntDeviceCtx, attachments));
  _addGLResource(rtn);

  return rtn;
}

GLIndexBufferShPtr GLResourceManager::createIndexBuffer(
    GLIndexBuffer::IndexType indexType,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  CHECK(!_prntDeviceCtx.expired());

  // TODO(croot): make thread safe?
  GLIndexBufferShPtr rtn(
      new GLIndexBuffer(_prntDeviceCtx, indexType, accessType, accessFreq));
  _addGLResource(rtn);

  return rtn;
}

GLIndexBufferShPtr GLResourceManager::createIndexBuffer(
    uint64_t numBytes,
    GLIndexBuffer::IndexType indexType,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  CHECK(!_prntDeviceCtx.expired());

  // TODO(croot): make thread safe?
  GLIndexBufferShPtr rtn(
      new GLIndexBuffer(_prntDeviceCtx, numBytes, indexType, accessType, accessFreq));
  _addGLResource(rtn);

  return rtn;
}

GLIndexBufferShPtr GLResourceManager::createIndexBuffer(
    const std::vector<uint16_t>& items,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  CHECK(!_prntDeviceCtx.expired());

  // TODO(croot): make thread safe?
  GLIndexBufferShPtr rtn(
      new GLIndexBuffer(_prntDeviceCtx, items, accessType, accessFreq));
  _addGLResource(rtn);

  return rtn;
}

GLIndexBufferShPtr GLResourceManager::createIndexBuffer(
    const std::vector<uint32_t>& items,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  CHECK(!_prntDeviceCtx.expired());

  // TODO(croot): make thread safe?
  GLIndexBufferShPtr rtn(
      new GLIndexBuffer(_prntDeviceCtx, items, accessType, accessFreq));
  _addGLResource(rtn);

  return rtn;
}

GLIndirectDrawVertexBufferShPtr GLResourceManager::createIndirectDrawVertexBuffer(
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  CHECK(!_prntDeviceCtx.expired());

  // TODO(croot): make thread safe?
  GLIndirectDrawVertexBufferShPtr rtn(
      new GLIndirectDrawVertexBuffer(_prntDeviceCtx, accessType, accessFreq));
  _addGLResource(rtn);

  return rtn;
}

GLIndirectDrawVertexBufferShPtr GLResourceManager::createIndirectDrawVertexBuffer(
    uint64_t numBytes,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  CHECK(!_prntDeviceCtx.expired());

  // TODO(croot): make thread safe?
  GLIndirectDrawVertexBufferShPtr rtn(
      new GLIndirectDrawVertexBuffer(_prntDeviceCtx, numBytes, accessType, accessFreq));
  _addGLResource(rtn);

  return rtn;
}

GLIndirectDrawVertexBufferShPtr GLResourceManager::createIndirectDrawVertexBuffer(
    const std::vector<IndirectDrawVertexData>& items,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  CHECK(!_prntDeviceCtx.expired());

  // TODO(croot): make thread safe?
  GLIndirectDrawVertexBufferShPtr rtn(
      new GLIndirectDrawVertexBuffer(_prntDeviceCtx, items, accessType, accessFreq));
  _addGLResource(rtn);

  return rtn;
}

GLIndirectDrawIndexBufferShPtr GLResourceManager::createIndirectDrawIndexBuffer(
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  CHECK(!_prntDeviceCtx.expired());

  // TODO(croot): make thread safe?
  GLIndirectDrawIndexBufferShPtr rtn(
      new GLIndirectDrawIndexBuffer(_prntDeviceCtx, accessType, accessFreq));
  _addGLResource(rtn);

  return rtn;
}

GLIndirectDrawIndexBufferShPtr GLResourceManager::createIndirectDrawIndexBuffer(
    size_t numBytes,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  CHECK(!_prntDeviceCtx.expired());

  // TODO(croot): make thread safe?
  GLIndirectDrawIndexBufferShPtr rtn(
      new GLIndirectDrawIndexBuffer(_prntDeviceCtx, numBytes, accessType, accessFreq));
  _addGLResource(rtn);

  return rtn;
}

GLIndirectDrawIndexBufferShPtr GLResourceManager::createIndirectDrawIndexBuffer(
    const std::vector<IndirectDrawIndexData>& items,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  CHECK(!_prntDeviceCtx.expired());

  // TODO(croot): make thread safe?
  GLIndirectDrawIndexBufferShPtr rtn(
      new GLIndirectDrawIndexBuffer(_prntDeviceCtx, items, accessType, accessFreq));
  _addGLResource(rtn);

  return rtn;
}

GLVertexBufferShPtr GLResourceManager::createVertexBuffer(BufferAccessType accessType,
                                                          BufferAccessFreq accessFreq) {
  CHECK(!_prntDeviceCtx.expired());

  // TODO(croot): make thread safe?
  GLVertexBufferShPtr rtn(new GLVertexBuffer(_prntDeviceCtx, accessType, accessFreq));
  _addGLResource(rtn);

  return rtn;
}

GLVertexBufferShPtr GLResourceManager::createVertexBuffer(uint64_t numBytes,
                                                          BufferAccessType accessType,
                                                          BufferAccessFreq accessFreq) {
  CHECK(!_prntDeviceCtx.expired());

  // TODO(croot): make thread safe?
  GLVertexBufferShPtr rtn(
      new GLVertexBuffer(_prntDeviceCtx, numBytes, accessType, accessFreq));
  _addGLResource(rtn);

  return rtn;
}

GLPixelBuffer2dShPtr GLResourceManager::createReadPixelBuffer2d(
    uint32_t width,
    uint32_t height,
    GLenum pixelFormat,
    GLenum pixelType,
    BufferAccessFreq accessFreq) {
  CHECK(!_prntDeviceCtx.expired());

  // TODO(croot): make thread safe?
  GLPixelBuffer2dShPtr rtn(new GLPixelBuffer2d(
      _prntDeviceCtx, width, height, pixelFormat, pixelType, nullptr, accessFreq));
  _addGLResource(rtn);

  return rtn;
}

GLPixelBuffer2dShPtr GLResourceManager::createReadPixelBuffer2d(
    uint32_t width,
    uint32_t height,
    GLenum pixelFormat,
    GLenum pixelType,
    GLvoid* data,
    BufferAccessFreq accessFreq) {
  CHECK(!_prntDeviceCtx.expired());

  // TODO(croot): make thread safe?
  GLPixelBuffer2dShPtr rtn(new GLPixelBuffer2d(
      _prntDeviceCtx, width, height, pixelFormat, pixelType, data, accessFreq));
  _addGLResource(rtn);

  return rtn;
}

GLUniformBufferShPtr GLResourceManager::createUniformBuffer(BufferAccessType accessType,
                                                            BufferAccessFreq accessFreq) {
  CHECK(!_prntDeviceCtx.expired());

  // TODO(croot): make thread safe?
  GLUniformBufferShPtr rtn(new GLUniformBuffer(_prntDeviceCtx, accessType, accessFreq));
  _addGLResource(rtn);

  return rtn;
}

GLUniformBufferShPtr GLResourceManager::createUniformBuffer(uint64_t numBytes,
                                                            BufferAccessType accessType,
                                                            BufferAccessFreq accessFreq) {
  CHECK(!_prntDeviceCtx.expired());

  // TODO(croot): make thread safe?
  GLUniformBufferShPtr rtn(
      new GLUniformBuffer(_prntDeviceCtx, numBytes, accessType, accessFreq));
  _addGLResource(rtn);

  return rtn;
}

GLShaderStorageBufferShPtr GLResourceManager::createShaderStorageBuffer(
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  CHECK(!_prntDeviceCtx.expired());

  // TODO(croot): make thread safe?
  GLShaderStorageBufferShPtr rtn(
      new GLShaderStorageBuffer(_prntDeviceCtx, accessType, accessFreq));
  _addGLResource(rtn);

  return rtn;
}

GLShaderStorageBufferShPtr GLResourceManager::createShaderStorageBuffer(
    uint64_t numBytes,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  CHECK(!_prntDeviceCtx.expired());

  // TODO(croot): make thread safe?
  GLShaderStorageBufferShPtr rtn(
      new GLShaderStorageBuffer(_prntDeviceCtx, numBytes, accessType, accessFreq));
  _addGLResource(rtn);

  return rtn;
}

GLVertexArrayShPtr GLResourceManager::createVertexArray() {
  CHECK(!_prntDeviceCtx.expired());

  // TODO(croot): make thread safe?
  GLVertexArrayShPtr rtn(new GLVertexArray(_prntDeviceCtx));
  _addGLResource(rtn);

  return rtn;
}

GLVertexArrayShPtr GLResourceManager::createVertexArray(
    const VboAttrToShaderAttrMap& vboAttrToShaderAttrMap,
    const GLIndexBufferShPtr& iboPtr) {
  CHECK(!_prntDeviceCtx.expired());

  // TODO(croot): make thread safe?
  GLVertexArrayShPtr rtn(
      new GLVertexArray(_prntDeviceCtx, vboAttrToShaderAttrMap, iboPtr));
  _addGLResource(rtn);

  for (auto& item : vboAttrToShaderAttrMap) {
    item.first->_addVertexArray(rtn);
  }

  if (iboPtr) {
    iboPtr->_addVertexArray(rtn);
  }

  return rtn;
}

GLVertexArrayShPtr GLResourceManager::createVertexArray(
    const VboLayoutAttrToShaderAttrMap& vboLayoutAttrToShaderAttrMap,
    const GLIndexBufferShPtr& iboPtr) {
  CHECK(!_prntDeviceCtx.expired());

  // TODO(croot): make thread safe?
  GLVertexArrayShPtr rtn(
      new GLVertexArray(_prntDeviceCtx, vboLayoutAttrToShaderAttrMap, iboPtr));
  _addGLResource(rtn);

  for (auto& item : vboLayoutAttrToShaderAttrMap) {
    item.first.first->_addVertexArray(rtn);
  }

  if (iboPtr) {
    iboPtr->_addVertexArray(rtn);
  }

  return rtn;
}

GLVertexArrayShPtr GLResourceManager::createInstancingVertexArray(
    const VboLayoutAttrToShaderAttrMap& instancedAttrMap,
    const VboLayoutAttrToShaderAttrMap& instancesAttrMap,
    const uint32_t numInstancesPerAttr,
    const GLIndexBufferShPtr& instancedIboPtr) {
  CHECK(!_prntDeviceCtx.expired());
  // TODO(croot): make thread safe?
  GLVertexArrayShPtr rtn(new GLVertexArray(_prntDeviceCtx,
                                           instancedAttrMap,
                                           instancesAttrMap,
                                           numInstancesPerAttr,
                                           instancedIboPtr));
  _addGLResource(rtn);

  for (auto& item : instancedAttrMap) {
    item.first.first->_addVertexArray(rtn);
  }

  for (auto& item : instancesAttrMap) {
    item.first.first->_addVertexArray(rtn);
  }

  if (instancedIboPtr) {
    instancedIboPtr->_addVertexArray(rtn);
  }

  return rtn;
}

const GLResourceShPtr GLResourceManager::getSharedResourcePtr(
    const GLResource* rsrc) const {
  for (auto rsrc_wk_ptr : _glResources) {
    auto rsrc_sh_ptr = rsrc_wk_ptr.lock();
    if (rsrc_sh_ptr && rsrc_sh_ptr.get() == rsrc) {
      return rsrc_sh_ptr;
    }
  }
  return nullptr;
}

GLResourceShPtr GLResourceManager::getSharedResourcePtr(const GLResource* rsrc) {
  auto rtn = static_cast<const GLResourceManager&>(*this).getSharedResourcePtr(
      static_cast<const GLResource*>(rsrc));
  return const_cast<GLResourceShPtr&>(rtn);
}

void GLResourceManager::_addGLResource(GLResourceShPtr glResource) {
  // do a purge of any delete resources first
  _glResources.erase(
      std::remove_if(_glResources.begin(),
                     _glResources.end(),
                     [](auto& glResource) { return glResource.expired(); }),
      _glResources.end());

  RUNTIME_EX_ASSERT(_currRsrcId < std::numeric_limits<decltype(_currRsrcId)>::max(),
                    "The maximum resource limit reached.");

  glResource->_rsrcId = _currRsrcId++;
  _glResources.emplace_back(glResource);
}

}  // namespace GL
}  // namespace Rendering
