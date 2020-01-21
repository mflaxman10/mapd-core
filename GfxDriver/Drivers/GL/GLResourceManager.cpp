#include "GfxDriver/Drivers/GL/GLResourceManager.h"

#include <exception>

#include "GfxDriver/Drivers/GL/Pipeline/GLMaterial.h"
#include "GfxDriver/Drivers/GL/Pipeline/GLPrimitiveAssembly.h"
#include "GfxDriver/Drivers/GL/Resources/GLBaseBuffer.h"

#define DEBUG_LOG_RESOURCE_ADD_REMOVE 0
#define DEBUG_BOUND_DESTRUCTIONS 0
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
        resource->cleanupResourceBase();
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

resource_ptr<Shader> GLResourceManager::createShader(
    const std::string& resource_tracking_string,
    ShaderManager::BuilderShPtrVector& builders) {
  auto r(std::make_unique<GLShader>(device_ctx_));
  r->initResource(resource_tracking_string, builders);
  return make_resource_ptr<Shader>(addResource(std::move(r), resource_tracking_string));
}

resource_ptr<Shader> GLResourceManager::cloneShaderFrom(const Shader* src_shader) {
  auto r(std::make_unique<GLShader>(device_ctx_));
  auto src_gl_shader = static_cast<const GLShader*>(src_shader);
  src_gl_shader->cloneTo(*r);
  auto resource_tracking_string = r->getTrackingData().origin;
  return make_resource_ptr<Shader>(addResource(std::move(r), resource_tracking_string));
}

resource_ptr<Texture2d> GLResourceManager::createTexture2d(
    const std::string& resource_tracking_string,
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
  return make_resource_ptr<Texture2d>(
      addResource(std::move(r), resource_tracking_string));
}

resource_ptr<Texture2dArray> GLResourceManager::createTexture2dArray(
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
  return make_resource_ptr<Texture2dArray>(
      addResource(std::move(r), resource_tracking_string));
}

resource_ptr<Framebuffer> GLResourceManager::createFramebuffer(
    const std::string& resource_tracking_string,
    AttachmentManager& attachment_mgr) {
  auto r(std::make_unique<GLFramebuffer>(device_ctx_, attachment_mgr));
  return make_resource_ptr<Framebuffer>(
      addResource(std::move(r), resource_tracking_string));
}

resource_ptr<GLVertexArray> GLResourceManager::createVertexArray(
    const std::string& resource_tracking_string,
    const Material& material,
    const VboLayoutAttrToShaderAttrMap& vbo_layout_attr_to_shader_attr_map,
    IndexBuffer* ibo) {
  auto r(std::make_unique<GLVertexArray>(
      device_ctx_, material, vbo_layout_attr_to_shader_attr_map, ibo));
  return make_resource_ptr<GLVertexArray>(
      addResource(std::move(r), resource_tracking_string));
}

resource_ptr<GLVertexArray> GLResourceManager::createInstancingVertexArray(
    const std::string& resource_tracking_string,
    const Material& material,
    const VboLayoutAttrToShaderAttrMap& instanced_attr_map,
    const VboLayoutAttrToShaderAttrMap& instances_attr_map,
    const uint32_t num_instances_per_attr,
    IndexBuffer* instanced_ibo) {
  auto r(std::make_unique<GLVertexArray>(device_ctx_,
                                         material,
                                         instanced_attr_map,
                                         instances_attr_map,
                                         num_instances_per_attr,
                                         instanced_ibo));
  return make_resource_ptr<GLVertexArray>(
      addResource(std::move(r), resource_tracking_string));
}

void GLResourceManager::destroyShader(resource_ptr<Shader> shader) {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, true);
  removeResource(unlockResourcePtr(shader), ResourceType::kShader);
}

void GLResourceManager::destroyTexture2d(resource_ptr<Texture2d> tex) {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, true);
  removeResource(unlockResourcePtr(tex), ResourceType::kTexture2d);
}

void GLResourceManager::destroyTexture2dArray(resource_ptr<Texture2dArray> tex_array) {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, true);
  removeResource(unlockResourcePtr(tex_array), ResourceType::kTexture2dArray);
}

void GLResourceManager::destroyFramebuffer(resource_ptr<Framebuffer> framebuffer) {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, true);
  if (OpenGLContext::getGLFromDevice(device_ctx_)->getBoundFramebuffer() ==
      framebuffer.get()) {
    LOG_IF(WARNING, DEBUG_BOUND_DESTRUCTIONS)
        << "Destroying currently-bound Framebuffer '"
        << framebuffer->getTrackingData().origin << "'";
    OpenGLContext::getGLFromDevice(device_ctx_)->bindFramebuffer(nullptr);
  }
  removeResource(unlockResourcePtr(framebuffer), ResourceType::kFramebuffer);
}

void GLResourceManager::destroyVertexArray(resource_ptr<GLVertexArray> vao) {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, true);
  if (OpenGLContext::getGLFromDevice(device_ctx_)->getBoundVertexArray() == vao.get()) {
    LOG_IF(WARNING, DEBUG_BOUND_DESTRUCTIONS)
        << "Destroying currently-bound VAO '" << vao->getTrackingData().origin << "'";
    OpenGLContext::getGLFromDevice(device_ctx_)->bindVertexArray(nullptr);
  }
  removeResource(unlockResourcePtr(vao), ResourceType::kVertexArray);
}

resource_ptr<Buffer> GLResourceManager::createBaseBuffer(
    const std::string& resource_tracking_string,
    BufferType buffer_type,
    BufferAccessType access_type = BufferAccessType::kHostVisible,
    BufferAccessFreq access_freq = BufferAccessFreq::kStatic) {
  auto r(
      std::make_unique<GLBaseBuffer>(device_ctx_, buffer_type, access_type, access_freq));
  return make_resource_ptr<Buffer>(addResource(std::move(r), resource_tracking_string));
}

resource_ptr<Buffer> GLResourceManager::createBaseBuffer(
    const std::string& resource_tracking_string,
    BufferType buffer_type,
    uint64_t num_bytes,
    BufferAccessType access_type = BufferAccessType::kHostVisible,
    BufferAccessFreq access_freq = BufferAccessFreq::kStatic) {
  auto r(std::make_unique<GLBaseBuffer>(
      device_ctx_, buffer_type, num_bytes, access_type, access_freq));
  return make_resource_ptr<Buffer>(addResource(std::move(r), resource_tracking_string));
}

void GLResourceManager::destroyBaseBuffer(resource_ptr<Buffer> buffer) {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, true);
  removeResource(unlockResourcePtr(buffer), buffer->getResourceType());
}

Resource* GLResourceManager::addResource(ResourceUqPtr&& resource,
                                         const std::string& resource_tracking_string) {
#if DEBUG_LOG_RESOURCE_ADD_REMOVE
  LOG(INFO) << "GLRM " << device_ctx_.getGpuId() << " creating "
            << to_string(resource->getResourceType()) << " resource for "
            << resource_tracking_string << " at " << std::hex << resource.get();
#endif
  Resource* raw_resource = resource.get();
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
  resources_[rsrc_id]->setResourceId(rsrc_id);
  // store the creation info
#if STORE_STACK_TRACE
  resources_[rsrc_id]->_setTrackingData(
      {resource_tracking_string, getCurrentStackTrace()});
#else
  resources_[rsrc_id]->setTrackingData({resource_tracking_string, ""});
#endif
  return raw_resource;
}

void GLResourceManager::removeResource(Resource* resource, ResourceType resourceType) {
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
    const Material& material,
    const VboLayoutAttrToShaderAttrMap& vbo_layout_attr_to_shader_attr_map,
    IndexBuffer* ibo) const {
  return std::make_unique<GLPrimitiveAssembly>(device_ctx_,
                                               resource_tracking_string,
                                               material,
                                               vbo_layout_attr_to_shader_attr_map,
                                               ibo);
}

PrimitiveAssemblyUqPtr GLResourceManager::createPrimitiveAssembly(
    const std::string& resource_tracking_string,
    const Material& material,
    const VboLayoutAttrToShaderAttrMap& instanced_attr_map,
    const VboLayoutAttrToShaderAttrMap& instances_attr_map,
    const uint32_t num_instances_per_attr,
    IndexBuffer* instanced_ibo) const {
  return std::make_unique<GLPrimitiveAssembly>(device_ctx_,
                                               resource_tracking_string,
                                               material,
                                               instanced_attr_map,
                                               instances_attr_map,
                                               num_instances_per_attr,
                                               instanced_ibo);
}

MaterialUqPtr GLResourceManager::createMaterial(
    const std::string& resource_tracking_string,
    ShaderManager::BuilderShPtrVector& builders) const {
  return std::make_unique<GLMaterial>(device_ctx_, resource_tracking_string, builders);
}

MaterialUqPtr GLResourceManager::cloneMaterial(const Material& material_to_clone) const {
  return std::make_unique<GLMaterial>(device_ctx_, material_to_clone);
}

const GLResourceManager::Stats GLResourceManager::getStats() const {
  Stats stats = {};
  for (auto const& resource : resources_) {
    if (resource.get()) {
      switch (resource->getResourceType()) {
        case ResourceType::kShader:
          stats.num_shaders++;
          break;
        case ResourceType::kFramebuffer:
          stats.num_framebuffers++;
          break;
        case ResourceType::kVertexArray:
          stats.num_primitive_assemblies++;
          break;
        case ResourceType::kTexture2d: {
          stats.num_textures++;
          auto const texture = static_cast<GLTexture2d*>(resource.get());
          stats.bytes_used_textures += texture->getWidth() * texture->getHeight() *
                                       texture->getNumSamples() *
                                       pixelFormatDataSize(texture->getPixelFormat());
        } break;
        case ResourceType::kTexture2dArray: {
          stats.num_texture_arrays++;
          auto const texture_array = static_cast<GLTexture2dArray*>(resource.get());
          stats.bytes_used_textures +=
              texture_array->getWidth() * texture_array->getHeight() *
              texture_array->getDepth() * texture_array->getNumSamples() *
              pixelFormatDataSize(texture_array->getPixelFormat());
        } break;
        case ResourceType::kVertexBuffer:
        case ResourceType::kIndexBuffer:
        case ResourceType::kUniformBuffer:
        case ResourceType::kPixelBuffer:
        case ResourceType::kIndirectDrawVertexBuffer:
        case ResourceType::kIndirectDrawIndexBuffer:
        case ResourceType::kShaderStorageBuffer: {
          auto const buffer = static_cast<Buffer*>(resource.get());
          auto const buffer_type_index = static_cast<int>(buffer->getType());
          stats.num_buffers[buffer_type_index]++;
          stats.bytes_used_buffers[buffer_type_index] += buffer->getNumBytes();
        } break;
      }
    }
  }
  return stats;
}

}  // namespace GL
}  // namespace GfxDriver
