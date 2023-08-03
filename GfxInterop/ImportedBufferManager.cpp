#include "GfxInterop/ImportedBufferManager.h"

#include "GfxDriver/DeviceContext.h"

namespace gfx {

ImportedBufferManager::ImportedBufferManager(DeviceContext& device_ctx,
                                             CudaMgr_Namespace::CudaMgr* cuda_mgr)
    : device_ctx_(device_ctx), cuda_mgr_{cuda_mgr} {}

ImportedBufferManager::BuffersAndDescriptor ImportedBufferManager::createImportedBuffer(
    std::string_view resource_tracking_string,
    const BufferCreateInfo& create_info) {
  BuffersAndDescriptor result;

  auto& resource_mgr = device_ctx_.getResourceManager();

  // if CUDA available, allocate memory with CUDA and wrap a device-local buffer
#ifdef HAVE_CUDA
  if (cuda_mgr_) {
    // allocate memory
    auto const gpu_id = device_ctx_.getGpuId();
    result.descriptor.handle = cuda_mgr_->allocateDeviceMem(create_info.size, gpu_id);
    CHECK(result.descriptor.handle);

    // get map and find the allocation we just made
    // @TODO separate this allocation from slab allocations
    // @TODO allocate it FROM a slab with DataMgr (offset?)
    auto const device_memory_allocation_map =
        cuda_mgr_->getDeviceMemoryAllocationMap().getMap();
    auto const itr = device_memory_allocation_map.find(
        reinterpret_cast<CudaMgr_Namespace::DeviceMemoryAllocationMap::DevicePtr>(
            result.descriptor.handle));
    CHECK(itr != device_memory_allocation_map.end()) << "Failed to find CUDA allocation";

    // the actual CreateInfo
    BufferCreateInfo ci{create_info};

    // get handle and export FD
    ci.import_allocation_fd = cuda_mgr_->exportHandle(itr->second.handle);
    CHECK_GE(ci.import_allocation_fd, 0) << "Failed to export CUDA allocation";

    // for an imported CUDA buffer, buffer must be DeviceLocal
    // previously this would have been ExternalApi, but that's
    // only when you then want to EXPORT the buffer back to CUDA
    // which we are no longer doing
    ci.access_type = gfx::BufferAccessType::kDeviceLocal;

    // create buffer
    result.imported_buffer = resource_mgr.createBuffer(resource_tracking_string, ci);
    CHECK(result.imported_buffer);
  }
#endif

  // otherwise we need a host-visible buffer
  if (result.descriptor.handle == nullptr) {
    // the actual CreateInfo
    gfx::HostVisibleBufferCreateInfo ci{
        create_info.buffer_type, create_info.size, create_info.usage};

    // create buffer
    result.host_visible_buffer =
        resource_mgr.createHostVisibleBuffer(resource_tracking_string, ci);
    CHECK(result.host_visible_buffer);

    // map it (permanently)
    result.host_visible_buffer->map((void**)&result.descriptor.handle);
    CHECK(result.descriptor.handle);
  }

  // the size
  result.descriptor.num_bytes = create_info.size;

  // done
  return result;
}

void ImportedBufferManager::destroyImportedBuffer(
    ImportedBufferManager::BuffersAndDescriptor&& buffers_and_descriptor) {
  // destroy buffer
  auto& resource_mgr = device_ctx_.getResourceManager();
  if (buffers_and_descriptor.imported_buffer) {
    // destroy imported buffer
    CHECK(!buffers_and_descriptor.host_visible_buffer);
    resource_mgr.destroyBuffer(std::move(buffers_and_descriptor.imported_buffer));
  } else {
    // unmap and destroy host-visible buffer
    CHECK(buffers_and_descriptor.host_visible_buffer);
    CHECK(buffers_and_descriptor.host_visible_buffer->isMapped());
    buffers_and_descriptor.host_visible_buffer->unmap();
    resource_mgr.destroyHostVisibleBuffer(
        std::move(buffers_and_descriptor.host_visible_buffer));
  }

#ifdef HAVE_CUDA
  // free allocation
  if (cuda_mgr_) {
    CHECK(buffers_and_descriptor.descriptor.handle);
    CHECK_GT(buffers_and_descriptor.descriptor.num_bytes, 0u);
    cuda_mgr_->freeDeviceMem(buffers_and_descriptor.descriptor.handle);
  }
#endif
}

}  // namespace gfx
