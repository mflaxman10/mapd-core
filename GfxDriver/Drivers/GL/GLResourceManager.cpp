#include "GLResourceManager.h"
#include "OpenGLContext.h"
#include "Types.h"

#define STORE_STACK_TRACE 0

#if STORE_STACK_TRACE
#include <Shared/StackTrace.h>
#endif

using namespace gl;

#define DEBUG_LOG_RESOURCE_ADD_REMOVE 1

namespace GfxDriver {
namespace GL {

GLResourceManager::GLResourceManager(const DeviceContext& deviceCtx)
    : _deviceCtx(deviceCtx), _currRsrcIdOLD(0) {}

GLResourceManager::~GLResourceManager() {
  _cleanupResources();
}

void GLResourceManager::_cleanupResources() {
  // anything to clean up?
  if (_glResourcesOLD.size() == 0 && _glResources.size() == 0) {
    return;
  }

  // TODO(croot): make thread safe?
  // OLD ShPtr resources
  for (auto& resource : _glResourcesOLD) {
    if (!resource.expired()) {
      resource.lock()->_cleanupResource();

      // we're deleting the resource manager before the resources
      // themselves have been cleaned up.
      // We to cleanup the resource and invalidate those objects from further use
    }
  }
  _glResourcesOLD.clear();

  // NEW UqPtr resources
  bool any_leaked_resources = false;
  for (auto& resource : _glResources) {
    if (resource) {
      if (!any_leaked_resources) {
        LOG(WARNING) << "GLRM " << _deviceCtx.getGpuId()
                     << " The following resources remain undestroyed at shutdown:";
        any_leaked_resources = true;
      }
      LOG(WARNING) << "GLRM " << _deviceCtx.getGpuId() << " * "
                   << to_string(resource->_rsrcType) << " resource at " << std::hex
                   << resource.get() << std::dec << " created for "
                   << resource->_resourceTrackingString;
      resource->_cleanupResource();
    }
  }
  if (!any_leaked_resources) {
    LOG(INFO) << "GLRM " << _deviceCtx.getGpuId()
              << " shut down neatly; no leaked resources";
  }
  _glResources.clear();
}

GLShaderShPtr GLResourceManager::createShader(const std::string& vertexShaderSrc,
                                              const std::string& fragmentShaderSrc,
                                              const std::string& geometryShaderSrc) {
  GLShaderShPtr rtn(new GLShader(_deviceCtx));
  _addGLResourceOLD(rtn);
  rtn->_initResource(vertexShaderSrc, fragmentShaderSrc, geometryShaderSrc);

  return rtn;
}

#ifdef HAVE_SPIRV
GLShaderShPtr GLResourceManager::createShader(const spirv_t& vertexShaderSpv,
                                              const spirv_t& fragmentShaderSpv,
                                              const spirv_t& geomShaderSpv) {
  GLShaderShPtr rtn(new GLShader(_deviceCtx));
  _addGLResourceOLD(rtn);
  rtn->_initResource(vertexShaderSpv, fragmentShaderSpv, geomShaderSpv);

  return rtn;
}
#endif

GLShaderShPtr GLResourceManager::cloneShader(const GLShader& src,
                                             const DeviceContext& targetDevice) {
  auto gl_context = OpenGLContext::getGLFromDevice(targetDevice);
  GLShaderShPtr rtn(new GLShader(targetDevice));
  gl_context->getResourceManager()._addGLResourceOLD(rtn);
  src._clone(*rtn);
  return rtn;
}

GLTexture2d* GLResourceManager::createTexture2d(const std::string& resourceTrackingString,
                                                uint32_t width,
                                                uint32_t height,
                                                GLenum internalFormat,
                                                GLenum pixelFormat,
                                                GLenum pixelType,
                                                uint32_t numSamples,
                                                const GLTexture2dSampleProps& sampleProps,
                                                const GLvoid* pixelData) {
  // TODO(croot): make thread safe?
  GLTexture2dUqPtr uq_ptr = std::make_unique<GLTexture2d>(_deviceCtx,
                                                          width,
                                                          height,
                                                          internalFormat,
                                                          pixelFormat,
                                                          pixelType,
                                                          numSamples,
                                                          sampleProps,
                                                          pixelData);
  return reinterpret_cast<GLTexture2d*>(
      _addGLResource(std::move(uq_ptr), resourceTrackingString));
}

GLTexture2dArray* GLResourceManager::createTexture2dArray(
    const std::string& resourceTrackingString,
    uint32_t width,
    uint32_t height,
    uint32_t depth,
    GLenum internalFormat,
    uint32_t numSamples,
    const GLTexture2dSampleProps& sampleProps) {
  // TODO(croot): make thread safe?
  GLTexture2dArrayUqPtr uq_ptr = std::make_unique<GLTexture2dArray>(
      _deviceCtx, width, height, depth, internalFormat, numSamples, sampleProps);
  return reinterpret_cast<GLTexture2dArray*>(
      _addGLResource(std::move(uq_ptr), resourceTrackingString));
}

GLTexture2dArray* GLResourceManager::createTexture2dArray(
    const std::string& resourceTrackingString,
    const std::vector<GLTexture2d*>& initTextures) {
  // TODO(croot): make thread safe?
  GLTexture2dArrayUqPtr uq_ptr =
      std::make_unique<GLTexture2dArray>(_deviceCtx, initTextures);
  return reinterpret_cast<GLTexture2dArray*>(
      _addGLResource(std::move(uq_ptr), resourceTrackingString));
}

GLFramebufferShPtr GLResourceManager::createFramebuffer(
    const GLFramebufferAttachmentMap& attachments) {
  // TODO(croot): make thread safe?
  GLFramebufferShPtr rtn(new GLFramebuffer(_deviceCtx, attachments));
  _addGLResourceOLD(rtn);

  return rtn;
}

GLIndexBufferShPtr GLResourceManager::createIndexBuffer(
    GLIndexBuffer::IndexType indexType,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLIndexBufferShPtr rtn(
      new GLIndexBuffer(_deviceCtx, indexType, accessType, accessFreq));
  _addGLResourceOLD(rtn);

  return rtn;
}

GLIndexBufferShPtr GLResourceManager::createIndexBuffer(
    uint64_t numBytes,
    GLIndexBuffer::IndexType indexType,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLIndexBufferShPtr rtn(
      new GLIndexBuffer(_deviceCtx, numBytes, indexType, accessType, accessFreq));
  _addGLResourceOLD(rtn);

  return rtn;
}

GLIndexBufferShPtr GLResourceManager::createIndexBuffer(
    const std::vector<uint16_t>& items,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLIndexBufferShPtr rtn(new GLIndexBuffer(_deviceCtx, items, accessType, accessFreq));
  _addGLResourceOLD(rtn);

  return rtn;
}

GLIndexBufferShPtr GLResourceManager::createIndexBuffer(
    const std::vector<uint32_t>& items,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLIndexBufferShPtr rtn(new GLIndexBuffer(_deviceCtx, items, accessType, accessFreq));
  _addGLResourceOLD(rtn);

  return rtn;
}

GLIndirectDrawVertexBufferShPtr GLResourceManager::createIndirectDrawVertexBuffer(
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLIndirectDrawVertexBufferShPtr rtn(
      new GLIndirectDrawVertexBuffer(_deviceCtx, accessType, accessFreq));
  _addGLResourceOLD(rtn);

  return rtn;
}

GLIndirectDrawVertexBufferShPtr GLResourceManager::createIndirectDrawVertexBuffer(
    uint64_t numBytes,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLIndirectDrawVertexBufferShPtr rtn(
      new GLIndirectDrawVertexBuffer(_deviceCtx, numBytes, accessType, accessFreq));
  _addGLResourceOLD(rtn);

  return rtn;
}

GLIndirectDrawVertexBufferShPtr GLResourceManager::createIndirectDrawVertexBuffer(
    const std::vector<IndirectDrawVertexData>& items,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLIndirectDrawVertexBufferShPtr rtn(
      new GLIndirectDrawVertexBuffer(_deviceCtx, items, accessType, accessFreq));
  _addGLResourceOLD(rtn);

  return rtn;
}

GLIndirectDrawIndexBufferShPtr GLResourceManager::createIndirectDrawIndexBuffer(
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLIndirectDrawIndexBufferShPtr rtn(
      new GLIndirectDrawIndexBuffer(_deviceCtx, accessType, accessFreq));
  _addGLResourceOLD(rtn);

  return rtn;
}

GLIndirectDrawIndexBufferShPtr GLResourceManager::createIndirectDrawIndexBuffer(
    size_t numBytes,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLIndirectDrawIndexBufferShPtr rtn(
      new GLIndirectDrawIndexBuffer(_deviceCtx, numBytes, accessType, accessFreq));
  _addGLResourceOLD(rtn);

  return rtn;
}

GLIndirectDrawIndexBufferShPtr GLResourceManager::createIndirectDrawIndexBuffer(
    const std::vector<IndirectDrawIndexData>& items,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLIndirectDrawIndexBufferShPtr rtn(
      new GLIndirectDrawIndexBuffer(_deviceCtx, items, accessType, accessFreq));
  _addGLResourceOLD(rtn);

  return rtn;
}

GLVertexBufferShPtr GLResourceManager::createVertexBuffer(BufferAccessType accessType,
                                                          BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLVertexBufferShPtr rtn(new GLVertexBuffer(_deviceCtx, accessType, accessFreq));
  _addGLResourceOLD(rtn);

  return rtn;
}

GLVertexBufferShPtr GLResourceManager::createVertexBuffer(uint64_t numBytes,
                                                          BufferAccessType accessType,
                                                          BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLVertexBufferShPtr rtn(
      new GLVertexBuffer(_deviceCtx, numBytes, accessType, accessFreq));
  _addGLResourceOLD(rtn);

  return rtn;
}

GLPixelBuffer2dShPtr GLResourceManager::createReadPixelBuffer2d(
    uint32_t width,
    uint32_t height,
    GLenum pixelFormat,
    GLenum pixelType,
    BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLPixelBuffer2dShPtr rtn(new GLPixelBuffer2d(
      _deviceCtx, width, height, pixelFormat, pixelType, nullptr, accessFreq));
  _addGLResourceOLD(rtn);

  return rtn;
}

GLPixelBuffer2dShPtr GLResourceManager::createReadPixelBuffer2d(
    uint32_t width,
    uint32_t height,
    GLenum pixelFormat,
    GLenum pixelType,
    GLvoid* data,
    BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLPixelBuffer2dShPtr rtn(new GLPixelBuffer2d(
      _deviceCtx, width, height, pixelFormat, pixelType, data, accessFreq));
  _addGLResourceOLD(rtn);

  return rtn;
}

GLUniformBufferShPtr GLResourceManager::createUniformBuffer(BufferAccessType accessType,
                                                            BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLUniformBufferShPtr rtn(new GLUniformBuffer(_deviceCtx, accessType, accessFreq));
  _addGLResourceOLD(rtn);

  return rtn;
}

GLUniformBufferShPtr GLResourceManager::createUniformBuffer(uint64_t numBytes,
                                                            BufferAccessType accessType,
                                                            BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLUniformBufferShPtr rtn(
      new GLUniformBuffer(_deviceCtx, numBytes, accessType, accessFreq));
  _addGLResourceOLD(rtn);

  return rtn;
}

GLShaderStorageBufferShPtr GLResourceManager::createShaderStorageBuffer(
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLShaderStorageBufferShPtr rtn(
      new GLShaderStorageBuffer(_deviceCtx, accessType, accessFreq));
  _addGLResourceOLD(rtn);

  return rtn;
}

GLShaderStorageBufferShPtr GLResourceManager::createShaderStorageBuffer(
    uint64_t numBytes,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLShaderStorageBufferShPtr rtn(
      new GLShaderStorageBuffer(_deviceCtx, numBytes, accessType, accessFreq));
  _addGLResourceOLD(rtn);

  return rtn;
}

GLVertexArrayShPtr GLResourceManager::createVertexArray() {
  // TODO(croot): make thread safe?
  GLVertexArrayShPtr rtn(new GLVertexArray(_deviceCtx));
  _addGLResourceOLD(rtn);

  return rtn;
}

GLVertexArrayShPtr GLResourceManager::createVertexArray(
    const VboAttrToShaderAttrMap& vboAttrToShaderAttrMap,
    const GLIndexBufferShPtr& iboPtr) {
  // TODO(croot): make thread safe?
  GLVertexArrayShPtr rtn(new GLVertexArray(_deviceCtx, vboAttrToShaderAttrMap, iboPtr));
  _addGLResourceOLD(rtn);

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
  // TODO(croot): make thread safe?
  GLVertexArrayShPtr rtn(
      new GLVertexArray(_deviceCtx, vboLayoutAttrToShaderAttrMap, iboPtr));
  _addGLResourceOLD(rtn);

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
  // TODO(croot): make thread safe?
  GLVertexArrayShPtr rtn(new GLVertexArray(_deviceCtx,
                                           instancedAttrMap,
                                           instancesAttrMap,
                                           numInstancesPerAttr,
                                           instancedIboPtr));
  _addGLResourceOLD(rtn);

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

void GLResourceManager::destroyTexture2d(GLTexture2d* texPtr) {
  DeviceContext::ContextGuard ctx_guard(&_deviceCtx, true);
  if (OpenGLContext::getGLFromDevice(_deviceCtx)->getBoundTexture2d() == texPtr) {
    OpenGLContext::getGLFromDevice(_deviceCtx)->bindTexture2d(nullptr);
  }
  _removeGLResource(texPtr, GLResourceType::TEXTURE_2D);
}

void GLResourceManager::destroyTexture2dArray(GLTexture2dArray* texArrayPtr) {
  DeviceContext::ContextGuard ctx_guard(&_deviceCtx, true);
  if (OpenGLContext::getGLFromDevice(_deviceCtx)->getBoundTexture2dArray() ==
      texArrayPtr) {
    OpenGLContext::getGLFromDevice(_deviceCtx)->bindTexture2dArray(nullptr);
  }
  _removeGLResource(texArrayPtr, GLResourceType::TEXTURE_2D_ARRAY);
}

const GLResourceShPtr GLResourceManager::getSharedResourcePtr(
    const GLResource* rsrc) const {
  for (auto rsrc_wk_ptr : _glResourcesOLD) {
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

void GLResourceManager::_addGLResourceOLD(GLResourceShPtr glResource) {
  // do a purge of any delete resources first
  _glResourcesOLD.erase(
      std::remove_if(_glResourcesOLD.begin(),
                     _glResourcesOLD.end(),
                     [](auto& glResource) { return glResource.expired(); }),
      _glResourcesOLD.end());

  RUNTIME_EX_ASSERT(_currRsrcIdOLD < std::numeric_limits<decltype(_currRsrcIdOLD)>::max(),
                    "The maximum resource limit reached.");

  glResource->_rsrcId = _currRsrcIdOLD++;
  _glResourcesOLD.emplace_back(glResource);
}

GLResource* GLResourceManager::_addGLResource(GLResourceUqPtr&& glResource,
                                              const std::string& resourceTrackingString) {
#if DEBUG_LOG_RESOURCE_ADD_REMOVE
  LOG(INFO) << "GLRM " << _deviceCtx.getGpuId() << " creating "
            << to_string(glResource->_rsrcType) << " resource for "
            << resourceTrackingString << " at " << std::hex << glResource.get();
#endif
  GLResource* raw_ptr = glResource.get();
  ResourceId rsrc_id;
  // do we have any resusable Resource IDs
  if (_freeRsrcIds.size()) {
    // get a free Resource ID and check that it's in range
    rsrc_id = _freeRsrcIds.back();
    _freeRsrcIds.pop_back();
    CHECK(rsrc_id >= 0 && rsrc_id < _glResources.size());
    // check that this slot in the list is empty, and replace
    CHECK(_glResources[rsrc_id] == nullptr);
    _glResources[rsrc_id] = std::move(glResource);
  } else {
    // no free Resource IDs available, so allocate a new one
    rsrc_id = _glResources.size();
    // add new resource to the end of the list
    _glResources.emplace_back(std::move(glResource));
  }
  // store the Resource ID
  _glResources[rsrc_id]->_rsrcId = rsrc_id;
  // store the creation info
  _glResources[rsrc_id]->_resourceTrackingString = resourceTrackingString;
#if STORE_STACK_TRACE
  _glResources[rsrc_id]->_resourceTrackingStackTrace = getCurrentStackTrace();
#endif
  return raw_ptr;
}

void GLResourceManager::_removeGLResource(GLResource* glResource,
                                          GLResourceType resourceType) {
  // we must be asked to remove something
  CHECK(glResource != nullptr) << "GLRM " << _deviceCtx.getGpuId()
                               << "Asked to remove null " << to_string(resourceType)
                               << " resource";
  auto itr = std::find_if(_glResources.begin(),
                          _glResources.end(),
                          [this, glResource, resourceType](auto& resource) {
                            if (resource.get() == glResource) {
                              // and it must be of the matching type
                              CHECK(glResource->getResourceType() == resourceType)
                                  << "GLRM " << _deviceCtx.getGpuId()
                                  << "Asked to remove resource that is not a "
                                  << to_string(resourceType);
                              return true;
                            }
                            return false;
                          });
  // assert if we don't find it, or we do but it's the wrong type
  RUNTIME_EX_ASSERT(itr != _glResources.end(),
                    "Failed to find given " + to_string(resourceType) + " resource");
#if DEBUG_LOG_RESOURCE_ADD_REMOVE
  LOG(INFO) << "GLRM " << _deviceCtx.getGpuId() << " destroying "
            << to_string(glResource->_rsrcType) << " resource for "
            << glResource->_resourceTrackingString << " at " << std::hex << glResource;
#endif
  // capture the Resource ID
  ResourceId rsrc_id = glResource->getRsrcId().second;
  // validate that the the ID matches where we found it
  // these should never happen unless something is badly wrong
  CHECK(rsrc_id >= 0 && rsrc_id < _glResources.size())
      << "Resource ID (" << rsrc_id << ") invalid";
  CHECK(_glResources[rsrc_id].get() == glResource)
      << "Resource ID (" << rsrc_id << ") is not the right resource";
  // null the UqPtr which will call the resource object destructor
  // which will release any GL resources
  _glResources[rsrc_id] = nullptr;
  // the UqPtr stays in the list as null, which marks it as reusable
  // add the relinquished Resource ID to the free list
  _freeRsrcIds.push_back(rsrc_id);
}

}  // namespace GL
}  // namespace GfxDriver
