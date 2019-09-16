#include "GfxDriver/Drivers/GL/GLResourceManager.h"

#include <exception>

#include "GfxDriver/Drivers/GL/Pipeline/GLMaterial.h"
#include "GfxDriver/Drivers/GL/Pipeline/GLPrimitiveAssembly.h"

#define DEBUG_LOG_RESOURCE_ADD_REMOVE 0
#define STORE_STACK_TRACE 0

#if STORE_STACK_TRACE
#include <Shared/StackTrace.h>
#endif

namespace GfxDriver {
namespace GL {

GLResourceManager::GLResourceManager(const DeviceContext& device_ctx,
                                     const ShaderManager& shader_mgr)
    : ResourceManager(device_ctx, shader_mgr) {}

GLResourceManager::~GLResourceManager() {
  _cleanupResources();
}

void GLResourceManager::_cleanupResources() {
  // anything to clean up?
  if (resources_.size() == 0) {
    return;
  }

  // clean up
  uint32_t num_leaked_resources = 0;
  std::exception_ptr first_cleanup_exception;
  for (auto& resource : resources_) {
    if (resource) {
      if (++num_leaked_resources == 1) {
        LOG(WARNING) << "GLRM " << device_ctx_.getGpuId()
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
    LOG(WARNING) << "GLRM " << device_ctx_.getGpuId() << " had " << num_leaked_resources
                 << " at shutdown!";
  }
  resources_.clear();
}

Shader* GLResourceManager::createShader(const std::string& resource_tracking_string,
                                        ShaderManager::BuilderShPtrVector& builders) {
  auto r(std::make_unique<GLShader>(device_ctx_));
  r->_initResource(resource_tracking_string, builders);
  return static_cast<Shader*>(_addResource(std::move(r), resource_tracking_string));
}

Shader* GLResourceManager::cloneShaderFrom(const Shader* src_shader) {
  auto r(std::make_unique<GLShader>(device_ctx_));
  auto src_gl_shader = static_cast<const GLShader*>(src_shader);
  src_gl_shader->_cloneTo(*r);
  auto resource_tracking_string = r->getTrackingData().origin;
  return static_cast<Shader*>(_addResource(std::move(r), resource_tracking_string));
}

Texture2d* GLResourceManager::createTexture2d(const std::string& resource_tracking_string,
                                              uint32_t width,
                                              uint32_t height,
                                              PixelFormat pixel_format,
                                              uint32_t num_samples,
                                              TextureSamplerState sampler_state,
                                              const void* pixel_data) {
  auto r(std::make_unique<GLTexture2d>(device_ctx_,
                                       width,
                                       height,
                                       pixel_format,
                                       num_samples,
                                       std::move(sampler_state),
                                       pixel_data));
  return static_cast<Texture2d*>(_addResource(std::move(r), resource_tracking_string));
}

Texture2dArray* GLResourceManager::createTexture2dArray(
    const std::string& resource_tracking_string,
    uint32_t width,
    uint32_t height,
    uint32_t depth,
    PixelFormat pixel_format,
    uint32_t num_samples,
    TextureSamplerState sampler_state) {
  auto r(std::make_unique<GLTexture2dArray>(device_ctx_,
                                            width,
                                            height,
                                            depth,
                                            pixel_format,
                                            num_samples,
                                            std::move(sampler_state)));
  return static_cast<Texture2dArray*>(
      _addResource(std::move(r), resource_tracking_string));
}

Framebuffer* GLResourceManager::createFramebuffer(
    const std::string& resource_tracking_string,
    AttachmentManager& attachment_mgr) {
  auto r(std::make_unique<GLFramebuffer>(device_ctx_, attachment_mgr));
  return static_cast<Framebuffer*>(_addResource(std::move(r), resource_tracking_string));
}

Buffer* GLResourceManager::createIndexBuffer(const std::string& resource_tracking_string,
                                             GLIndexBuffer::IndexType index_type,
                                             BufferAccessType access_type,
                                             BufferAccessFreq access_freq) {
  auto r(
      std::make_unique<GLIndexBuffer>(device_ctx_, index_type, access_type, access_freq));
  return static_cast<Buffer*>(_addResource(std::move(r), resource_tracking_string));
}

Buffer* GLResourceManager::createIndexBuffer(const std::string& resource_tracking_string,
                                             uint64_t num_bytes,
                                             GLIndexBuffer::IndexType index_type,
                                             BufferAccessType access_type,
                                             BufferAccessFreq access_freq) {
  auto r(std::make_unique<GLIndexBuffer>(
      device_ctx_, num_bytes, index_type, access_type, access_freq));
  return static_cast<Buffer*>(_addResource(std::move(r), resource_tracking_string));
}

Buffer* GLResourceManager::createIndexBuffer(const std::string& resource_tracking_string,
                                             const std::vector<uint16_t>& items,
                                             BufferAccessType access_type,
                                             BufferAccessFreq access_freq) {
  auto r(std::make_unique<GLIndexBuffer>(device_ctx_, items, access_type, access_freq));
  return static_cast<Buffer*>(_addResource(std::move(r), resource_tracking_string));
}

Buffer* GLResourceManager::createIndexBuffer(const std::string& resource_tracking_string,
                                             const std::vector<uint32_t>& items,
                                             BufferAccessType access_type,
                                             BufferAccessFreq access_freq) {
  auto r(std::make_unique<GLIndexBuffer>(device_ctx_, items, access_type, access_freq));
  return static_cast<Buffer*>(_addResource(std::move(r), resource_tracking_string));
}

Buffer* GLResourceManager::createIndirectDrawVertexBuffer(
    const std::string& resource_tracking_string,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto r(std::make_unique<GLIndirectDrawVertexBuffer>(
      device_ctx_, access_type, access_freq));
  return static_cast<Buffer*>(_addResource(std::move(r), resource_tracking_string));
}

Buffer* GLResourceManager::createIndirectDrawVertexBuffer(
    const std::string& resource_tracking_string,
    uint64_t num_bytes,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto r(std::make_unique<GLIndirectDrawVertexBuffer>(
      device_ctx_, num_bytes, access_type, access_freq));
  return static_cast<Buffer*>(_addResource(std::move(r), resource_tracking_string));
}

Buffer* GLResourceManager::createIndirectDrawVertexBuffer(
    const std::string& resource_tracking_string,
    const std::vector<IndirectDrawVertexData>& items,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto r(std::make_unique<GLIndirectDrawVertexBuffer>(
      device_ctx_, items, access_type, access_freq));
  return static_cast<Buffer*>(_addResource(std::move(r), resource_tracking_string));
}

Buffer* GLResourceManager::createIndirectDrawIndexBuffer(
    const std::string& resource_tracking_string,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto r(
      std::make_unique<GLIndirectDrawIndexBuffer>(device_ctx_, access_type, access_freq));
  return static_cast<Buffer*>(_addResource(std::move(r), resource_tracking_string));
}

Buffer* GLResourceManager::createIndirectDrawIndexBuffer(
    const std::string& resource_tracking_string,
    size_t num_bytes,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto r(std::make_unique<GLIndirectDrawIndexBuffer>(
      device_ctx_, num_bytes, access_type, access_freq));
  return static_cast<Buffer*>(_addResource(std::move(r), resource_tracking_string));
}

Buffer* GLResourceManager::createIndirectDrawIndexBuffer(
    const std::string& resource_tracking_string,
    const std::vector<IndirectDrawIndexData>& items,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto r(std::make_unique<GLIndirectDrawIndexBuffer>(
      device_ctx_, items, access_type, access_freq));
  return static_cast<Buffer*>(_addResource(std::move(r), resource_tracking_string));
}

Buffer* GLResourceManager::createVertexBuffer(const std::string& resource_tracking_string,
                                              BufferAccessType access_type,
                                              BufferAccessFreq access_freq) {
  auto r(std::make_unique<GLVertexBuffer>(device_ctx_, access_type, access_freq));
  return static_cast<Buffer*>(_addResource(std::move(r), resource_tracking_string));
}

Buffer* GLResourceManager::createVertexBuffer(const std::string& resource_tracking_string,
                                              uint64_t num_bytes,
                                              BufferAccessType access_type,
                                              BufferAccessFreq access_freq) {
  auto r(
      std::make_unique<GLVertexBuffer>(device_ctx_, num_bytes, access_type, access_freq));
  return static_cast<Buffer*>(_addResource(std::move(r), resource_tracking_string));
}

Buffer* GLResourceManager::createPixelBuffer(const std::string& resource_tracking_string,
                                             uint32_t width,
                                             uint32_t height,
                                             PixelFormat pixel_format,
                                             BufferAccessFreq access_freq) {
  auto r(std::make_unique<GLPixelBuffer2d>(
      device_ctx_, width, height, pixel_format, nullptr, access_freq));
  return static_cast<Buffer*>(_addResource(std::move(r), resource_tracking_string));
}

Buffer* GLResourceManager::createPixelBuffer(const std::string& resource_tracking_string,
                                             uint32_t width,
                                             uint32_t height,
                                             PixelFormat pixel_format,
                                             void* pixel_data,
                                             BufferAccessFreq access_freq) {
  auto r(std::make_unique<GLPixelBuffer2d>(
      device_ctx_, width, height, pixel_format, pixel_data, access_freq));
  return static_cast<Buffer*>(_addResource(std::move(r), resource_tracking_string));
}

Buffer* GLResourceManager::createUniformBuffer(
    const std::string& resource_tracking_string,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto r(std::make_unique<GLUniformBuffer>(device_ctx_, access_type, access_freq));
  return static_cast<Buffer*>(_addResource(std::move(r), resource_tracking_string));
}

Buffer* GLResourceManager::createUniformBuffer(
    const std::string& resource_tracking_string,
    uint64_t num_bytes,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto r(std::make_unique<GLUniformBuffer>(
      device_ctx_, num_bytes, access_type, access_freq));
  return static_cast<Buffer*>(_addResource(std::move(r), resource_tracking_string));
}

Buffer* GLResourceManager::createShaderStorageBuffer(
    const std::string& resource_tracking_string,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto r(std::make_unique<GLShaderStorageBuffer>(device_ctx_, access_type, access_freq));
  return static_cast<Buffer*>(_addResource(std::move(r), resource_tracking_string));
}

Buffer* GLResourceManager::createShaderStorageBuffer(
    const std::string& resource_tracking_string,
    uint64_t num_bytes,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto r(std::make_unique<GLShaderStorageBuffer>(
      device_ctx_, num_bytes, access_type, access_freq));
  return static_cast<Buffer*>(_addResource(std::move(r), resource_tracking_string));
}

GLVertexArray* GLResourceManager::createVertexArray(
    const std::string& resource_tracking_string,
    const VboLayoutAttrToShaderAttrMap& vbo_layout_attr_to_shader_attr_map,
    GLIndexBuffer* iboPtr) {
  auto r(std::make_unique<GLVertexArray>(
      device_ctx_, vbo_layout_attr_to_shader_attr_map, iboPtr));
  return static_cast<GLVertexArray*>(
      _addResource(std::move(r), resource_tracking_string));
}

GLVertexArray* GLResourceManager::createInstancingVertexArray(
    const std::string& resource_tracking_string,
    const VboLayoutAttrToShaderAttrMap& instanced_attr_map,
    const VboLayoutAttrToShaderAttrMap& instances_attr_map,
    const uint32_t num_instances_per_attr,
    GLIndexBuffer* instanced_ibo_ptr) {
  auto r(std::make_unique<GLVertexArray>(device_ctx_,
                                         instanced_attr_map,
                                         instances_attr_map,
                                         num_instances_per_attr,
                                         instanced_ibo_ptr));
  return static_cast<GLVertexArray*>(
      _addResource(std::move(r), resource_tracking_string));
}

void GLResourceManager::destroyShader(Shader* shader_ptr) {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, true);
  if (OpenGLContext::getGLFromDevice(device_ctx_)->getBoundShader() == shader_ptr) {
    OpenGLContext::getGLFromDevice(device_ctx_)->bindShader(nullptr);
  }
  _removeResource(shader_ptr, ResourceType::kShader);
}

void GLResourceManager::destroyTexture2d(Texture2d* tex_ptr) {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, true);
  if (OpenGLContext::getGLFromDevice(device_ctx_)->getBoundTexture2d() == tex_ptr) {
    OpenGLContext::getGLFromDevice(device_ctx_)->bindTexture2d(nullptr);
  }
  _removeResource(tex_ptr, ResourceType::kTexture2d);
}

void GLResourceManager::destroyTexture2dArray(Texture2dArray* tex_array_ptr) {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, true);
  if (OpenGLContext::getGLFromDevice(device_ctx_)->getBoundTexture2dArray() ==
      tex_array_ptr) {
    OpenGLContext::getGLFromDevice(device_ctx_)->bindTexture2dArray(nullptr);
  }
  _removeResource(tex_array_ptr, ResourceType::kTexture2dArray);
}

void GLResourceManager::destroyFramebuffer(Framebuffer* framebuffer_ptr) {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, true);
  if (OpenGLContext::getGLFromDevice(device_ctx_)->getBoundFramebuffer() ==
      framebuffer_ptr) {
    OpenGLContext::getGLFromDevice(device_ctx_)->bindFramebuffer(nullptr);
  }
  _removeResource(framebuffer_ptr, ResourceType::kFramebuffer);
}

void GLResourceManager::destroyUniformBuffer(Buffer* buffer_ptr) {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, true);
  if (OpenGLContext::getGLFromDevice(device_ctx_)->getBoundUniformBuffer() ==
      buffer_ptr) {
    OpenGLContext::getGLFromDevice(device_ctx_)->bindUniformBuffer(nullptr);
  }
  _removeResource(buffer_ptr, ResourceType::kUniformBuffer);
}

void GLResourceManager::destroyShaderStorageBuffer(Buffer* buffer_ptr) {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, true);
  if (OpenGLContext::getGLFromDevice(device_ctx_)->getBoundShaderStorageBuffer() ==
      buffer_ptr) {
    OpenGLContext::getGLFromDevice(device_ctx_)->bindShaderStorageBuffer(nullptr);
  }
  _removeResource(buffer_ptr, ResourceType::kShaderStorageBuffer);
}

void GLResourceManager::destroyVertexBuffer(Buffer* buffer_ptr) {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, true);
  if (OpenGLContext::getGLFromDevice(device_ctx_)->getBoundVertexBuffer() == buffer_ptr) {
    OpenGLContext::getGLFromDevice(device_ctx_)->bindVertexBuffer(nullptr);
  }
  _removeResource(buffer_ptr, ResourceType::kVertexBuffer);
}

void GLResourceManager::destroyIndexBuffer(Buffer* buffer_ptr) {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, true);
  if (OpenGLContext::getGLFromDevice(device_ctx_)->getBoundIndexBuffer() == buffer_ptr) {
    OpenGLContext::getGLFromDevice(device_ctx_)->bindIndexBuffer(nullptr);
  }
  _removeResource(buffer_ptr, ResourceType::kIndexBuffer);
}

void GLResourceManager::destroyIndirectDrawVertexBuffer(Buffer* buffer_ptr) {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, true);
  if (OpenGLContext::getGLFromDevice(device_ctx_)->getBoundIndirectDrawVertexBuffer() ==
      buffer_ptr) {
    OpenGLContext::getGLFromDevice(device_ctx_)->bindIndirectDrawBuffer(nullptr);
  }
  _removeResource(buffer_ptr, ResourceType::kIndirectDrawVertexBuffer);
}

void GLResourceManager::destroyIndirectDrawIndexBuffer(Buffer* buffer_ptr) {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, true);
  if (OpenGLContext::getGLFromDevice(device_ctx_)->getBoundIndirectDrawIndexBuffer() ==
      buffer_ptr) {
    OpenGLContext::getGLFromDevice(device_ctx_)->bindIndirectDrawBuffer(nullptr);
  }
  _removeResource(buffer_ptr, ResourceType::kIndirectDrawIndexBuffer);
}

void GLResourceManager::destroyPixelBuffer(Buffer* pixel_buffer_ptr) {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, true);
  if (OpenGLContext::getGLFromDevice(device_ctx_)->getBoundReadPixelBuffer() ==
      pixel_buffer_ptr) {
    OpenGLContext::getGLFromDevice(device_ctx_)->bindReadPixelBuffer(nullptr);
  }
  if (OpenGLContext::getGLFromDevice(device_ctx_)->getBoundWritePixelBuffer() ==
      pixel_buffer_ptr) {
    OpenGLContext::getGLFromDevice(device_ctx_)->bindWritePixelBuffer(nullptr);
  }
  _removeResource(pixel_buffer_ptr, ResourceType::kPixelBuffer);
}

void GLResourceManager::destroyVertexArray(GLVertexArray* vao_ptr) {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, true);
  if (OpenGLContext::getGLFromDevice(device_ctx_)->getBoundVertexArray() == vao_ptr) {
    OpenGLContext::getGLFromDevice(device_ctx_)->bindVertexArray(nullptr);
  }
  _removeResource(vao_ptr, ResourceType::kVertexArray);
}

Resource* GLResourceManager::_addResource(ResourceUqPtr&& resource,
                                          const std::string& resource_tracking_string) {
#if DEBUG_LOG_RESOURCE_ADD_REMOVE
  LOG(INFO) << "GLRM " << device_ctx_.getGpuId() << " creating "
            << to_string(resource->getResourceType()) << " resource for "
            << resource_tracking_string << " at " << std::hex << resource.get();
#endif
  Resource* raw_ptr = resource.get();
  ResourceId rsrc_id;
  // do we have any resusable Resource IDs
  if (free_rsrc_ids_.size()) {
    // get a free Resource ID and check that it's in range
    rsrc_id = free_rsrc_ids_.back();
    free_rsrc_ids_.pop_back();
    CHECK(rsrc_id >= 0 && rsrc_id < resources_.size());
    // check that this slot in the list is empty, and replace
    CHECK(resources_[rsrc_id] == nullptr);
    resources_[rsrc_id] = std::move(resource);
  } else {
    // no free Resource IDs available, so allocate a new one
    rsrc_id = resources_.size();
    // add new resource to the end of the list
    resources_.emplace_back(std::move(resource));
  }
  // store the Resource ID
  resources_[rsrc_id]->_setResourceId(rsrc_id);
  // store the creation info
#if STORE_STACK_TRACE
  resources_[rsrc_id]->_setTrackingData(
      {resource_tracking_string, getCurrentStackTrace()});
#else
  resources_[rsrc_id]->_setTrackingData({resource_tracking_string, ""});
#endif
  return raw_ptr;
}

void GLResourceManager::_removeResource(Resource* resource, ResourceType resourceType) {
  // we must be asked to remove something
  CHECK(resource != nullptr) << "GLRM " << device_ctx_.getGpuId()
                             << "Asked to remove null " << to_string(resourceType)
                             << " resource";
  auto itr = std::find_if(resources_.begin(),
                          resources_.end(),
                          [this, resource, resourceType](auto& this_resource) {
                            if (this_resource.get() == resource) {
                              // and it must be of the matching type
                              CHECK(resource->getResourceType() == resourceType)
                                  << "GLRM " << device_ctx_.getGpuId()
                                  << "Asked to remove resource that is not a "
                                  << to_string(resourceType);
                              return true;
                            }
                            return false;
                          });
  // assert if we don't find it, or we do but it's the wrong type
  RUNTIME_EX_ASSERT(itr != resources_.end(),
                    "Failed to find given " + to_string(resourceType) + " resource");
#if DEBUG_LOG_RESOURCE_ADD_REMOVE
  LOG(INFO) << "GLRM " << device_ctx_.getGpuId() << " destroying "
            << to_string(resource->getResourceType()) << " resource for "
            << resource->getTrackingData().origin << " at " << std::hex << resource;
#endif
  // capture the Resource ID
  ResourceId rsrc_id = resource->getUniqueResourceId().second;
  // validate that the the ID matches where we found it
  // these should never happen unless something is badly wrong
  CHECK(rsrc_id >= 0 && rsrc_id < resources_.size())
      << "Resource ID (" << rsrc_id << ") invalid";
  CHECK(resources_[rsrc_id].get() == resource)
      << "Resource ID (" << rsrc_id << ") is not the right resource";
  // null the UqPtr which will call the resource object destructor
  // which will release any GL resources
  resources_[rsrc_id] = nullptr;
  // the UqPtr stays in the list as null, which marks it as reusable
  // add the relinquished Resource ID to the free list
  free_rsrc_ids_.push_back(rsrc_id);
}

PrimitiveAssemblyUqPtr GLResourceManager::createPrimitiveAssembly(
    const std::string& resource_tracking_string,
    const VboLayoutAttrToShaderAttrMap& vbo_layout_attr_to_shader_attr_map,
    Buffer* ibo_ptr) const {
  return std::make_unique<GLPrimitiveAssembly>(
      device_ctx_, resource_tracking_string, vbo_layout_attr_to_shader_attr_map, ibo_ptr);
}

PrimitiveAssemblyUqPtr GLResourceManager::createPrimitiveAssembly(
    const std::string& resource_tracking_string,
    const VboLayoutAttrToShaderAttrMap& instanced_attr_map,
    const VboLayoutAttrToShaderAttrMap& instances_attr_map,
    const uint32_t num_instances_per_attr,
    Buffer* instanced_ibo_ptr) const {
  return std::make_unique<GLPrimitiveAssembly>(device_ctx_,
                                               resource_tracking_string,
                                               instanced_attr_map,
                                               instances_attr_map,
                                               num_instances_per_attr,
                                               instanced_ibo_ptr);
}

MaterialUqPtr GLResourceManager::createMaterial(
    const std::string& resource_tracking_string,
    ShaderManager::BuilderShPtrVector& builders) const {
  return std::make_unique<GLMaterial>(device_ctx_, resource_tracking_string, builders);
}

MaterialUqPtr GLResourceManager::cloneMaterial(const Material& material_to_clone) const {
  return std::make_unique<GLMaterial>(device_ctx_, material_to_clone);
}

}  // namespace GL
}  // namespace GfxDriver
