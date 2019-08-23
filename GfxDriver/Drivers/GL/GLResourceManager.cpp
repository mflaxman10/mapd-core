#include "GLResourceManager.h"
#include "OpenGLContext.h"
#include "Types.h"

#include <exception>

#define DEBUG_LOG_RESOURCE_ADD_REMOVE 0
#define STORE_STACK_TRACE 0

#if STORE_STACK_TRACE
#include <Shared/StackTrace.h>
#endif

namespace GfxDriver {
namespace GL {

GLResourceManager::GLResourceManager(const DeviceContext& deviceCtx,
                                     const ShaderManager& shaderMgr)
    : ResourceManager(deviceCtx, shaderMgr), _currRsrcIdOLD(0) {}

GLResourceManager::~GLResourceManager() {
  _cleanupResources();
}

void GLResourceManager::_cleanupResources() {
  // anything to clean up?
  if (_resourcesOLD.size() == 0 && _resources.size() == 0) {
    return;
  }

  // TODO(croot): make thread safe?
  // OLD ShPtr resources
  for (auto& resource : _resourcesOLD) {
    if (!resource.expired()) {
      resource.lock()->_cleanupResource();

      // we're deleting the resource manager before the resources
      // themselves have been cleaned up.
      // We to cleanup the resource and invalidate those objects from further use
    }
  }
  _resourcesOLD.clear();

  // NEW UqPtr resources
  uint32_t num_leaked_resources = 0;
  std::exception_ptr first_cleanup_exception;
  for (auto& resource : _resources) {
    if (resource) {
      if (++num_leaked_resources == 1) {
        LOG(WARNING) << "GLRM " << _deviceCtx.getGpuId()
                     << " The following resources remain undestroyed at shutdown:";
      }
      LOG(WARNING) << "  " << to_string(resource->getResourceType()) << " resource at "
                   << std::hex << resource.get() << std::dec << " created for "
                   << resource->getTrackingData().origin;
      try {
        // try to clean it up, which may throw
        resource->_cleanupResource();
      } catch (...) {
        if (first_cleanup_exception) {
          // shit's on fire, yo!
          CHECK(false) << "Caught more than one resource clean-up exception; aborting!";
        } else {
          // catch just the first of any clean-up exceptions
          first_cleanup_exception = std::current_exception();
        }
      }
    }
  }
  // re-throw the first clean-up exception, if any
  if (first_cleanup_exception) {
    std::rethrow_exception(first_cleanup_exception);
  }
  // report any leaked resources
  if (num_leaked_resources) {
    LOG(WARNING) << "GLRM " << _deviceCtx.getGpuId() << " had " << num_leaked_resources
                 << " at shutdown!";
  }
  _resources.clear();
}

GLShaderShPtr GLResourceManager::createShader(
    const std::string& resourceTrackingString,
    ShaderManager::BuilderShPtrVector& builders) {
  GLShaderShPtr shader = std::make_shared<GLShader>(_deviceCtx);
  _addResourceOLD(shader);
  // @TODO(se) move resourceTrackingString to creation
  // and remove explicit _setTrackingData call once we
  // are handling Shader as a "new" resource
  shader->_initResource(resourceTrackingString, builders);
#if STORE_STACK_TRACE
  shader->_setTrackingData({resourceTrackingString, getCurrentStackTrace()});
#else
  shader->_setTrackingData({resourceTrackingString, ""});
#endif
  return shader;
}

GLShaderShPtr GLResourceManager::cloneShader(GLShader& src,
                                             const DeviceContext& targetDevice) {
  auto gl_context = OpenGLContext::getGLFromDevice(targetDevice);
  GLShaderShPtr clone = std::make_shared<GLShader>(targetDevice);
  // @TODO(se) ugly
  static_cast<GLResourceManager&>(gl_context->getResourceManager())
      ._addResourceOLD(clone);
  src._clone(*clone);
  return clone;
}

Texture2d* GLResourceManager::createTexture2d(const std::string& resourceTrackingString,
                                              uint32_t width,
                                              uint32_t height,
                                              PixelFormat pixelFormat,
                                              uint32_t numSamples,
                                              TextureSamplerState samplerState,
                                              const void* pixelData) {
  // TODO(croot): make thread safe?
  return static_cast<Texture2d*>(
      _addResource(std::make_unique<GLTexture2d>(_deviceCtx,
                                                 width,
                                                 height,
                                                 pixelFormat,
                                                 numSamples,
                                                 std::move(samplerState),
                                                 pixelData),
                   resourceTrackingString));
}

Texture2dArray* GLResourceManager::createTexture2dArray(
    const std::string& resourceTrackingString,
    uint32_t width,
    uint32_t height,
    uint32_t depth,
    PixelFormat pixelFormat,
    uint32_t numSamples,
    TextureSamplerState samplerState) {
  // TODO(croot): make thread safe?
  return static_cast<Texture2dArray*>(
      _addResource(std::make_unique<GLTexture2dArray>(_deviceCtx,
                                                      width,
                                                      height,
                                                      depth,
                                                      pixelFormat,
                                                      numSamples,
                                                      std::move(samplerState)),
                   resourceTrackingString));
}

Framebuffer* GLResourceManager::createFramebuffer(
    const std::string& resourceTrackingString,
    AttachmentManager& attachmentMgr) {
  // TODO(croot): make thread safe?
  return static_cast<Framebuffer*>(
      _addResource(std::make_unique<GLFramebuffer>(_deviceCtx, attachmentMgr),
                   resourceTrackingString));
}

GLIndexBufferShPtr GLResourceManager::createIndexBuffer(
    GLIndexBuffer::IndexType indexType,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLIndexBufferShPtr rtn(
      new GLIndexBuffer(_deviceCtx, indexType, accessType, accessFreq));
  _addResourceOLD(rtn);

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
  _addResourceOLD(rtn);

  return rtn;
}

GLIndexBufferShPtr GLResourceManager::createIndexBuffer(
    const std::vector<uint16_t>& items,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLIndexBufferShPtr rtn(new GLIndexBuffer(_deviceCtx, items, accessType, accessFreq));
  _addResourceOLD(rtn);

  return rtn;
}

GLIndexBufferShPtr GLResourceManager::createIndexBuffer(
    const std::vector<uint32_t>& items,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLIndexBufferShPtr rtn(new GLIndexBuffer(_deviceCtx, items, accessType, accessFreq));
  _addResourceOLD(rtn);

  return rtn;
}

GLIndirectDrawVertexBufferShPtr GLResourceManager::createIndirectDrawVertexBuffer(
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLIndirectDrawVertexBufferShPtr rtn(
      new GLIndirectDrawVertexBuffer(_deviceCtx, accessType, accessFreq));
  _addResourceOLD(rtn);

  return rtn;
}

GLIndirectDrawVertexBufferShPtr GLResourceManager::createIndirectDrawVertexBuffer(
    uint64_t numBytes,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLIndirectDrawVertexBufferShPtr rtn(
      new GLIndirectDrawVertexBuffer(_deviceCtx, numBytes, accessType, accessFreq));
  _addResourceOLD(rtn);

  return rtn;
}

GLIndirectDrawVertexBufferShPtr GLResourceManager::createIndirectDrawVertexBuffer(
    const std::vector<IndirectDrawVertexData>& items,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLIndirectDrawVertexBufferShPtr rtn(
      new GLIndirectDrawVertexBuffer(_deviceCtx, items, accessType, accessFreq));
  _addResourceOLD(rtn);

  return rtn;
}

GLIndirectDrawIndexBufferShPtr GLResourceManager::createIndirectDrawIndexBuffer(
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLIndirectDrawIndexBufferShPtr rtn(
      new GLIndirectDrawIndexBuffer(_deviceCtx, accessType, accessFreq));
  _addResourceOLD(rtn);

  return rtn;
}

GLIndirectDrawIndexBufferShPtr GLResourceManager::createIndirectDrawIndexBuffer(
    size_t numBytes,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLIndirectDrawIndexBufferShPtr rtn(
      new GLIndirectDrawIndexBuffer(_deviceCtx, numBytes, accessType, accessFreq));
  _addResourceOLD(rtn);

  return rtn;
}

GLIndirectDrawIndexBufferShPtr GLResourceManager::createIndirectDrawIndexBuffer(
    const std::vector<IndirectDrawIndexData>& items,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLIndirectDrawIndexBufferShPtr rtn(
      new GLIndirectDrawIndexBuffer(_deviceCtx, items, accessType, accessFreq));
  _addResourceOLD(rtn);

  return rtn;
}

GLVertexBufferShPtr GLResourceManager::createVertexBuffer(BufferAccessType accessType,
                                                          BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLVertexBufferShPtr rtn(new GLVertexBuffer(_deviceCtx, accessType, accessFreq));
  _addResourceOLD(rtn);

  return rtn;
}

GLVertexBufferShPtr GLResourceManager::createVertexBuffer(uint64_t numBytes,
                                                          BufferAccessType accessType,
                                                          BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLVertexBufferShPtr rtn(
      new GLVertexBuffer(_deviceCtx, numBytes, accessType, accessFreq));
  _addResourceOLD(rtn);

  return rtn;
}

GLPixelBuffer2dShPtr GLResourceManager::createReadPixelBuffer2d(
    uint32_t width,
    uint32_t height,
    PixelFormat pixelFormat,
    BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLPixelBuffer2dShPtr rtn(
      new GLPixelBuffer2d(_deviceCtx, width, height, pixelFormat, nullptr, accessFreq));
  _addResourceOLD(rtn);

  return rtn;
}

GLPixelBuffer2dShPtr GLResourceManager::createReadPixelBuffer2d(
    uint32_t width,
    uint32_t height,
    PixelFormat pixelFormat,
    void* pixelData,
    BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLPixelBuffer2dShPtr rtn(
      new GLPixelBuffer2d(_deviceCtx, width, height, pixelFormat, pixelData, accessFreq));
  _addResourceOLD(rtn);

  return rtn;
}

GLUniformBufferShPtr GLResourceManager::createUniformBuffer(BufferAccessType accessType,
                                                            BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLUniformBufferShPtr rtn(new GLUniformBuffer(_deviceCtx, accessType, accessFreq));
  _addResourceOLD(rtn);

  return rtn;
}

GLUniformBufferShPtr GLResourceManager::createUniformBuffer(uint64_t numBytes,
                                                            BufferAccessType accessType,
                                                            BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLUniformBufferShPtr rtn(
      new GLUniformBuffer(_deviceCtx, numBytes, accessType, accessFreq));
  _addResourceOLD(rtn);

  return rtn;
}

GLShaderStorageBufferShPtr GLResourceManager::createShaderStorageBuffer(
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLShaderStorageBufferShPtr rtn(
      new GLShaderStorageBuffer(_deviceCtx, accessType, accessFreq));
  _addResourceOLD(rtn);

  return rtn;
}

GLShaderStorageBufferShPtr GLResourceManager::createShaderStorageBuffer(
    uint64_t numBytes,
    BufferAccessType accessType,
    BufferAccessFreq accessFreq) {
  // TODO(croot): make thread safe?
  GLShaderStorageBufferShPtr rtn(
      new GLShaderStorageBuffer(_deviceCtx, numBytes, accessType, accessFreq));
  _addResourceOLD(rtn);

  return rtn;
}

GLVertexArray* GLResourceManager::createVertexArray(
    const std::string& resourceTrackingString,
    const VboLayoutAttrToShaderAttrMap& vboLayoutAttrToShaderAttrMap,
    const GLIndexBufferShPtr& iboPtr) {
  auto rtn = static_cast<GLVertexArray*>(_addResource(
      std::make_unique<GLVertexArray>(_deviceCtx, vboLayoutAttrToShaderAttrMap, iboPtr),
      resourceTrackingString));

  for (auto& item : vboLayoutAttrToShaderAttrMap) {
    item.first.first->_addVertexArray(rtn);
  }

  if (iboPtr) {
    iboPtr->_addVertexArray(rtn);
  }

  return rtn;
}

GLVertexArray* GLResourceManager::createInstancingVertexArray(
    const std::string& resourceTrackingString,
    const VboLayoutAttrToShaderAttrMap& instancedAttrMap,
    const VboLayoutAttrToShaderAttrMap& instancesAttrMap,
    const uint32_t numInstancesPerAttr,
    const GLIndexBufferShPtr& instancedIboPtr) {
  auto rtn = static_cast<GLVertexArray*>(
      _addResource(std::make_unique<GLVertexArray>(_deviceCtx,
                                                   instancedAttrMap,
                                                   instancesAttrMap,
                                                   numInstancesPerAttr,
                                                   instancedIboPtr),
                   resourceTrackingString));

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

void GLResourceManager::destroyTexture2d(Texture2d* texPtr) {
  DeviceContext::ContextGuard ctx_guard(&_deviceCtx, true);
  if (OpenGLContext::getGLFromDevice(_deviceCtx)->getBoundTexture2d() == texPtr) {
    OpenGLContext::getGLFromDevice(_deviceCtx)->bindTexture2d(nullptr);
  }
  _removeResource(texPtr, ResourceType::kTexture2d);
}

void GLResourceManager::destroyTexture2dArray(Texture2dArray* texArrayPtr) {
  DeviceContext::ContextGuard ctx_guard(&_deviceCtx, true);
  if (OpenGLContext::getGLFromDevice(_deviceCtx)->getBoundTexture2dArray() ==
      texArrayPtr) {
    OpenGLContext::getGLFromDevice(_deviceCtx)->bindTexture2dArray(nullptr);
  }
  _removeResource(texArrayPtr, ResourceType::kTexture2dArray);
}

void GLResourceManager::destroyFramebuffer(Framebuffer* framebufferPtr) {
  DeviceContext::ContextGuard ctx_guard(&_deviceCtx, true);
  if (OpenGLContext::getGLFromDevice(_deviceCtx)->getBoundFramebuffer() ==
      framebufferPtr) {
    OpenGLContext::getGLFromDevice(_deviceCtx)->bindFramebuffer(nullptr);
  }
  _removeResource(framebufferPtr, ResourceType::kFramebuffer);
}

void GLResourceManager::destroyVertexArray(GLVertexArray* vaoPtr) {
  DeviceContext::ContextGuard ctx_guard(&_deviceCtx, true);
  if (OpenGLContext::getGLFromDevice(_deviceCtx)->getBoundVertexArray() == vaoPtr) {
    OpenGLContext::getGLFromDevice(_deviceCtx)->bindVertexArray(nullptr);
  }
  _removeResource(vaoPtr, ResourceType::kVertexArray);
}

const ResourceShPtr GLResourceManager::getSharedResourcePtr(const Resource* rsrc) const {
  for (auto rsrc_wk_ptr : _resourcesOLD) {
    auto rsrc_sh_ptr = rsrc_wk_ptr.lock();
    if (rsrc_sh_ptr && rsrc_sh_ptr.get() == rsrc) {
      return rsrc_sh_ptr;
    }
  }
  return nullptr;
}

ResourceShPtr GLResourceManager::getSharedResourcePtr(const Resource* rsrc) {
  auto rtn = static_cast<const GLResourceManager&>(*this).getSharedResourcePtr(
      static_cast<const Resource*>(rsrc));
  return const_cast<ResourceShPtr&>(rtn);
}

void GLResourceManager::_addResourceOLD(ResourceShPtr resource) {
  // do a purge of any delete resources first
  _resourcesOLD.erase(std::remove_if(_resourcesOLD.begin(),
                                     _resourcesOLD.end(),
                                     [](auto& resource) { return resource.expired(); }),
                      _resourcesOLD.end());

  RUNTIME_EX_ASSERT(_currRsrcIdOLD < std::numeric_limits<decltype(_currRsrcIdOLD)>::max(),
                    "The maximum resource limit reached.");

  resource->_setResourceId(_currRsrcIdOLD);
  _currRsrcIdOLD++;
  _resourcesOLD.emplace_back(resource);
}

Resource* GLResourceManager::_addResource(ResourceUqPtr&& resource,
                                          const std::string& resourceTrackingString) {
#if DEBUG_LOG_RESOURCE_ADD_REMOVE
  LOG(INFO) << "GLRM " << _deviceCtx.getGpuId() << " creating "
            << to_string(resource->getResourceType()) << " resource for "
            << resourceTrackingString << " at " << std::hex << resource.get();
#endif
  Resource* raw_ptr = resource.get();
  ResourceId rsrc_id;
  // do we have any resusable Resource IDs
  if (_freeRsrcIds.size()) {
    // get a free Resource ID and check that it's in range
    rsrc_id = _freeRsrcIds.back();
    _freeRsrcIds.pop_back();
    CHECK(rsrc_id >= 0 && rsrc_id < _resources.size());
    // check that this slot in the list is empty, and replace
    CHECK(_resources[rsrc_id] == nullptr);
    _resources[rsrc_id] = std::move(resource);
  } else {
    // no free Resource IDs available, so allocate a new one
    rsrc_id = _resources.size();
    // add new resource to the end of the list
    _resources.emplace_back(std::move(resource));
  }
  // store the Resource ID
  _resources[rsrc_id]->_setResourceId(rsrc_id);
  // store the creation info
#if STORE_STACK_TRACE
  _resources[rsrc_id]->_setTrackingData({resourceTrackingString, getCurrentStackTrace()});
#else
  _resources[rsrc_id]->_setTrackingData({resourceTrackingString, ""});
#endif
  return raw_ptr;
}

void GLResourceManager::_removeResource(Resource* resource, ResourceType resourceType) {
  // we must be asked to remove something
  CHECK(resource != nullptr) << "GLRM " << _deviceCtx.getGpuId()
                             << "Asked to remove null " << to_string(resourceType)
                             << " resource";
  auto itr = std::find_if(_resources.begin(),
                          _resources.end(),
                          [this, resource, resourceType](auto& this_resource) {
                            if (this_resource.get() == resource) {
                              // and it must be of the matching type
                              CHECK(resource->getResourceType() == resourceType)
                                  << "GLRM " << _deviceCtx.getGpuId()
                                  << "Asked to remove resource that is not a "
                                  << to_string(resourceType);
                              return true;
                            }
                            return false;
                          });
  // assert if we don't find it, or we do but it's the wrong type
  RUNTIME_EX_ASSERT(itr != _resources.end(),
                    "Failed to find given " + to_string(resourceType) + " resource");
#if DEBUG_LOG_RESOURCE_ADD_REMOVE
  LOG(INFO) << "GLRM " << _deviceCtx.getGpuId() << " destroying "
            << to_string(resource->getResourceType()) << " resource for "
            << resource->getTrackingData().origin << " at " << std::hex << resource;
#endif
  // capture the Resource ID
  ResourceId rsrc_id = resource->getUniqueResourceId().second;
  // validate that the the ID matches where we found it
  // these should never happen unless something is badly wrong
  CHECK(rsrc_id >= 0 && rsrc_id < _resources.size())
      << "Resource ID (" << rsrc_id << ") invalid";
  CHECK(_resources[rsrc_id].get() == resource)
      << "Resource ID (" << rsrc_id << ") is not the right resource";
  // null the UqPtr which will call the resource object destructor
  // which will release any GL resources
  _resources[rsrc_id] = nullptr;
  // the UqPtr stays in the list as null, which marks it as reusable
  // add the relinquished Resource ID to the free list
  _freeRsrcIds.push_back(rsrc_id);
}

}  // namespace GL
}  // namespace GfxDriver
