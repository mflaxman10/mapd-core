#include "GfxDriver/Resources/ResourceManager.h"

#include "GfxDriver/DeviceContext.h"
#include "GfxDriver/Resources/Buffer.h"
#include "GfxDriver/Resources/HostVisibleBufferWrapper.h"
#include "GfxDriver/Resources/IndexBuffer.h"
#include "GfxDriver/Resources/IndirectDrawBuffer.h"
#include "GfxDriver/Resources/Pipeline.h"
#include "GfxDriver/Resources/RenderPass.h"
#include "GfxDriver/Resources/ShaderStorageBuffer.h"
#include "GfxDriver/Resources/Texture2d.h"
#include "GfxDriver/Resources/Texture2dArray.h"
#include "GfxDriver/Resources/UniformBuffer.h"
#include "GfxDriver/Resources/VertexBuffer.h"

#include "GfxDriver/Drivers/GL/Resources/GLPixelBuffer2d.h"

#define DEBUG_LOG_RESOURCE_ADD_REMOVE 0
#define STORE_STACK_TRACE 0

namespace gfx {

resource_ptr<BufferWrapper> ResourceManager::createBuffer(
    BufferType buffer_type,
    std::string_view resource_tracking_string,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto buffer =
      createBaseBuffer(resource_tracking_string, buffer_type, access_type, access_freq);
  resource_ptr<BufferWrapper> buffer_wrapper;
  switch (buffer_type) {
    case BufferType::kVertexBuffer:
      buffer_wrapper = make_resource_ptr<BufferWrapper, VertexBuffer>(std::move(buffer));
      break;
    case BufferType::kIndexBuffer:
      buffer_wrapper = make_resource_ptr<BufferWrapper, IndexBuffer>(std::move(buffer));
      break;
    case BufferType::kShaderStorageBuffer:
      buffer_wrapper =
          make_resource_ptr<BufferWrapper, ShaderStorageBuffer>(std::move(buffer));
      break;
    case BufferType::kIndirectDrawVertexBuffer:
      buffer_wrapper =
          make_resource_ptr<BufferWrapper, IndirectDrawVertexBuffer>(std::move(buffer));
      break;
    case BufferType::kIndirectDrawIndexBuffer:
      buffer_wrapper =
          make_resource_ptr<BufferWrapper, IndirectDrawIndexBuffer>(std::move(buffer));
      break;
    default:
      CHECK(false) << "Unsupported BufferType (" << to_string(buffer_type)
                   << ") in unsized createBuffer";
  }
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

resource_ptr<BufferWrapper> ResourceManager::createBuffer(
    BufferType buffer_type,
    std::string_view resource_tracking_string,
    uint64_t num_bytes,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto buffer = createBaseBuffer(
      resource_tracking_string, buffer_type, num_bytes, access_type, access_freq);
  resource_ptr<BufferWrapper> buffer_wrapper;
  switch (buffer_type) {
    case BufferType::kVertexBuffer:
      buffer_wrapper = make_resource_ptr<BufferWrapper, VertexBuffer>(std::move(buffer));
      break;
    case BufferType::kUniformBuffer:
      buffer_wrapper = make_resource_ptr<BufferWrapper, UniformBuffer>(std::move(buffer));
      break;
    case BufferType::kShaderStorageBuffer:
      buffer_wrapper =
          make_resource_ptr<BufferWrapper, ShaderStorageBuffer>(std::move(buffer));
      break;
    case BufferType::kIndirectDrawVertexBuffer:
      buffer_wrapper =
          make_resource_ptr<BufferWrapper, IndirectDrawVertexBuffer>(std::move(buffer));
      break;
    case BufferType::kIndirectDrawIndexBuffer:
      buffer_wrapper =
          make_resource_ptr<BufferWrapper, IndirectDrawIndexBuffer>(std::move(buffer));
      break;
    default:
      CHECK(false) << "Unsupported BufferType (" << to_string(buffer_type)
                   << ") in sized createBuffer";
  }
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

resource_ptr<BufferWrapper> ResourceManager::createIndexBuffer(
    std::string_view resource_tracking_string,
    IndexBufferDataType data_type,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto buffer = createBaseBuffer(
      resource_tracking_string, BufferType::kIndexBuffer, access_type, access_freq);
  auto buffer_wrapper =
      make_resource_ptr<BufferWrapper, IndexBuffer>(std::move(buffer), data_type);
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

resource_ptr<BufferWrapper> ResourceManager::createIndexBuffer(
    std::string_view resource_tracking_string,
    uint64_t num_bytes,
    IndexBufferDataType data_type,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto buffer = createBaseBuffer(resource_tracking_string,
                                 BufferType::kIndexBuffer,
                                 num_bytes,
                                 access_type,
                                 access_freq);
  auto buffer_wrapper =
      make_resource_ptr<BufferWrapper, IndexBuffer>(std::move(buffer), data_type);
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

resource_ptr<BufferWrapper> ResourceManager::createIndexBuffer(
    std::string_view resource_tracking_string,
    const std::vector<uint16_t>& items,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto buffer = createBaseBuffer(
      resource_tracking_string, BufferType::kIndexBuffer, access_type, access_freq);
  auto buffer_wrapper =
      make_resource_ptr<BufferWrapper, IndexBuffer>(std::move(buffer), items);
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

resource_ptr<BufferWrapper> ResourceManager::createIndexBuffer(
    std::string_view resource_tracking_string,
    const std::vector<uint32_t>& items,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto buffer = createBaseBuffer(
      resource_tracking_string, BufferType::kIndexBuffer, access_type, access_freq);
  auto buffer_wrapper =
      make_resource_ptr<BufferWrapper, IndexBuffer>(std::move(buffer), items);
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

resource_ptr<BufferWrapper> ResourceManager::createIndirectDrawVertexBuffer(
    std::string_view resource_tracking_string,
    const std::vector<IndirectDrawVertexData>& items,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto buffer = createBaseBuffer(resource_tracking_string,
                                 BufferType::kIndirectDrawVertexBuffer,
                                 access_type,
                                 access_freq);
  auto buffer_wrapper = make_resource_ptr<BufferWrapper, IndirectDrawVertexBuffer>(
      std::move(buffer), items);
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

resource_ptr<BufferWrapper> ResourceManager::createIndirectDrawIndexBuffer(
    std::string_view resource_tracking_string,
    const std::vector<IndirectDrawIndexData>& items,
    BufferAccessType access_type,
    BufferAccessFreq access_freq) {
  auto buffer = createBaseBuffer(resource_tracking_string,
                                 BufferType::kIndirectDrawIndexBuffer,
                                 access_type,
                                 access_freq);
  auto buffer_wrapper =
      make_resource_ptr<BufferWrapper, IndirectDrawIndexBuffer>(std::move(buffer), items);
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

resource_ptr<HostVisibleBufferWrapper> ResourceManager::createHostVisibleBuffer(
    BufferType buffer_type,
    std::string_view resource_tracking_string,
    uint64_t num_bytes) {
  return convertToHostVisibleBufferImpl(createBuffer(buffer_type,
                                                     resource_tracking_string,
                                                     num_bytes,
                                                     BufferAccessType::kHostVisible,
                                                     BufferAccessFreq::kDynamic));
}

resource_ptr<HostVisibleBufferWrapper> ResourceManager::convertToHostVisibleBuffer(
    resource_ptr<BufferWrapper>&& source_buffer) {
  // NOTE: it would probably make more sense to throw an error if the source_buffer is not
  // tagged as a kHostVisible buffer, but what if the caller wants to retain ownership of
  // the source_buffer after the throw as part of error resolution? How would we pass the
  // source_buffer rval back to the caller? One hacky way is to create a new exception
  // type that takes ownership of the source_buffer which can then be repossessed in a
  // catch.
  CHECK_EQ(source_buffer->getAccessType(), BufferAccessType::kHostVisible);
  return convertToHostVisibleBufferImpl(std::move(source_buffer));
}

resource_ptr<BufferWrapper> ResourceManager::createPixelBuffer(
    std::string_view resource_tracking_string,
    uint32_t width,
    uint32_t height,
    PixelFormat pixel_format) {
  auto buffer = createBaseBuffer(resource_tracking_string,
                                 BufferType::kPixelBuffer,
                                 BufferAccessType::kHostVisible,
                                 BufferAccessFreq::kDynamic);
  auto buffer_wrapper = make_resource_ptr<BufferWrapper, GL::GLPixelBuffer2d>(
      std::move(buffer), width, height, pixel_format, nullptr);
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

resource_ptr<BufferWrapper> ResourceManager::createPixelBuffer(
    std::string_view resource_tracking_string,
    uint32_t width,
    uint32_t height,
    PixelFormat pixel_format,
    void* pixel_data) {
  auto buffer = createBaseBuffer(resource_tracking_string,
                                 BufferType::kPixelBuffer,
                                 BufferAccessType::kHostVisible,
                                 BufferAccessFreq::kDynamic);
  auto buffer_wrapper = make_resource_ptr<BufferWrapper, GL::GLPixelBuffer2d>(
      std::move(buffer), width, height, pixel_format, pixel_data);
  CHECK(buffer_wrapper);
  return buffer_wrapper;
}

void ResourceManager::destroyTexture2d(resource_ptr<Texture2d> tex) {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, true);
  removeResource(unlockResourcePtr(tex), ResourceType::kTexture2d);
}

void ResourceManager::destroyTexture2dArray(resource_ptr<Texture2dArray> tex_array) {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, true);
  removeResource(unlockResourcePtr(tex_array), ResourceType::kTexture2dArray);
}

void ResourceManager::destroyBaseBuffer(resource_ptr<Buffer> buffer) {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, true);
  removeResource(unlockResourcePtr(buffer), buffer->getResourceType());
}

void ResourceManager::destroyBuffer(resource_ptr<BufferWrapper> buffer_wrapper) {
  CHECK(buffer_wrapper);
  CHECK(buffer_wrapper->buffer_);
  destroyBaseBuffer(std::move(buffer_wrapper->buffer_));
  unlockResourcePtr<BufferWrapper>(buffer_wrapper);
}

void ResourceManager::releaseSharedBuffer(
    shared_resource_ptr<BufferWrapper> buffer_wrapper) {
  CHECK(buffer_wrapper);
  CHECK(buffer_wrapper->buffer_);
  if (buffer_wrapper.use_count() == 1) {
    destroyBaseBuffer(std::move(buffer_wrapper->buffer_));
    unlockSharedResourcePtr<BufferWrapper>(buffer_wrapper);
  }
}

void ResourceManager::destroyHostVisibleBuffer(
    resource_ptr<HostVisibleBufferWrapper> buffer_wrapper) {
  CHECK(buffer_wrapper);
  if (buffer_wrapper->source_buffer_wrapper_) {
    if (buffer_wrapper->isMapped()) {
      buffer_wrapper->unmap();
    }
    destroyBuffer(std::move(buffer_wrapper->source_buffer_wrapper_));
  }
  unlockResourcePtr<HostVisibleBufferWrapper>(buffer_wrapper);
}

void ResourceManager::destroyPipeline(resource_ptr<Pipeline> pipeline) {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, true);
  removeResource(unlockResourcePtr(pipeline), ResourceType::kPipeline);
}

void ResourceManager::destroyRenderPass(resource_ptr<RenderPass> render_pass) {
  DeviceContext::ContextGuard ctx_guard(&device_ctx_, true);
  removeResource(unlockResourcePtr(render_pass), ResourceType::kRenderPass);
}

const ResourceManager::Stats ResourceManager::getStats() const {
  Stats stats = {};
  for (auto const& resource : resources_) {
    if (resource.get()) {
      switch (resource->getResourceType()) {
        case ResourceType::kShaderProgram:
          stats.num_shader_programs++;
          break;
        case ResourceType::kShaderModule:
          stats.num_shader_modules++;
          break;
        case ResourceType::kFramebuffer:
          stats.num_framebuffers++;
          break;
        case ResourceType::kVertexArray:
          stats.num_primitive_assemblies++;
          break;
        case ResourceType::kTexture2d: {
          stats.num_textures++;
          auto const texture = static_cast<Texture2d*>(resource.get());
          stats.bytes_used_textures += texture->getWidth() * texture->getHeight() *
                                       texture->getNumSamples() *
                                       pixelFormatDataSize(texture->getPixelFormat());
        } break;
        case ResourceType::kTexture2dArray: {
          stats.num_texture_arrays++;
          auto const texture_array = static_cast<Texture2dArray*>(resource.get());
          stats.bytes_used_textures +=
              texture_array->getWidth() * texture_array->getHeight() *
              texture_array->getDepth() * texture_array->getNumSamples() *
              pixelFormatDataSize(texture_array->getPixelFormat());
        } break;
        case ResourceType::kBaseBuffer:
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
        case ResourceType::kPipeline:
          stats.num_pipelines++;
        case ResourceType::kRenderPass:
          stats.num_render_passes++;
      }
    }
  }
  return stats;
}

Resource* ResourceManager::addResource(ResourceUqPtr&& resource,
                                       std::string_view resource_tracking_string) {
#if DEBUG_LOG_RESOURCE_ADD_REMOVE
  LOG(INFO) << "ResourceManager " << device_ctx_.getGpuId() << " creating "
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
  resources_[rsrc_id]->setTrackingData({std::string(resource_tracking_string), ""});
#endif
  return raw_resource;
}

void ResourceManager::removeResource(Resource* resource, ResourceType resourceType) {
  // we must be asked to remove something
  CHECK(resource != nullptr) << "ResourceManager " << device_ctx_.getGpuId()
                             << "Asked to remove null " << to_string(resourceType)
                             << " resource";
  auto itr = std::find_if(resources_.begin(),
                          resources_.end(),
                          [this, resource, resourceType](auto& this_resource) {
                            if (this_resource.get() == resource) {
                              // and it must be of the matching type
                              CHECK(resource->getResourceType() == resourceType)
                                  << "ResourceManager " << device_ctx_.getGpuId()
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
  LOG(INFO) << "ResourceManager " << device_ctx_.getGpuId() << " destroying "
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

void ResourceManager::cleanupResources() {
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
        LOG(WARNING) << "ResourceManager " << device_ctx_.getGpuId()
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
    LOG(WARNING) << "ResourceManager " << device_ctx_.getGpuId() << " had "
                 << num_leaked_resources << " at shutdown!";
  }
  resources_.clear();
}

}  // namespace gfx
