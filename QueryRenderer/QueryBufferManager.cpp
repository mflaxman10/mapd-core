#include "QueryRenderer/QueryBufferManager.h"

#include "CudaMgr/CudaMgr.h"
#include "DataMgr/DataMgr.h"
#include "GfxDriver/DeviceContext.h"

namespace QueryRenderer {

QueryBufferManager::QueryBufferManager(gfx::DeviceContext& device_ctx,
                                       Data_Namespace::DataMgr* data_mgr)
    : device_ctx_(device_ctx)
    , data_mgr_{data_mgr}
    , slab_address_table_{std::make_unique<SlabAddressTable>(
          device_ctx.getResourceManager())}
    , slabs_changed_{false}
    , slabs_changed_cbid_{0u} {
#ifdef HAVE_CUDA
  // register interest in device memory allocation map changed
  if (data_mgr_ && data_mgr_->getCudaMgr()) {
    slabs_changed_cbid_ =
        data_mgr_->getCudaMgr()->getDeviceMemoryAllocationMap().registerMapChangedCB(
            [this](auto&&... args) {
              return this->slabsChangedCB(std::forward<decltype(args)>(args)...);
            });
  }
#endif
}

QueryBufferManager::~QueryBufferManager() {
#ifdef HAVE_CUDA
  // unregister interest in device memory allocation map changed
  if (data_mgr_ && data_mgr_->getCudaMgr() && slabs_changed_cbid_) {
    data_mgr_->getCudaMgr()->getDeviceMemoryAllocationMap().unregisterMapChangedCB(
        slabs_changed_cbid_);
  }
#endif
}

QueryBufferManager::BuffersAndDescriptor QueryBufferManager::createImportedBuffer(
    std::string_view resource_tracking_string,
    const gfx::BufferCreateInfo& create_info) {
  BuffersAndDescriptor result;

  auto& resource_mgr = device_ctx_.getResourceManager();

  // if CUDA available, allocate memory with CUDA and wrap a device-local buffer
#ifdef HAVE_CUDA
  if (data_mgr_ && data_mgr_->getCudaMgr()) {
    // allocate memory
    auto const gpu_id = device_ctx_.getGpuId();
    result.descriptor.handle =
        data_mgr_->getCudaMgr()->allocateDeviceMem(create_info.size, gpu_id);
    CHECK(result.descriptor.handle);

    // get map and find the allocation we just made
    // @TODO separate this allocation from slab allocations
    // @TODO allocate it FROM a slab with DataMgr (offset?)
    auto const device_memory_allocation_map =
        data_mgr_->getCudaMgr()->getDeviceMemoryAllocationMap().getMap();
    auto const itr = device_memory_allocation_map.find(
        reinterpret_cast<CudaMgr_Namespace::DeviceMemoryAllocationMap::DevicePtr>(
            result.descriptor.handle));
    CHECK(itr != device_memory_allocation_map.end()) << "Failed to find CUDA allocation";

    // the actual CreateInfo
    gfx::BufferCreateInfo ci{create_info};

    // get handle and export FD
    ci.import_allocation_fd = data_mgr_->getCudaMgr()->exportHandle(itr->second.handle);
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

void QueryBufferManager::destroyImportedBuffer(
    QueryBufferManager::BuffersAndDescriptor&& buffers_and_descriptor) {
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
  if (data_mgr_ && data_mgr_->getCudaMgr()) {
    CHECK(buffers_and_descriptor.descriptor.handle);
    CHECK_GT(buffers_and_descriptor.descriptor.num_bytes, 0u);
    data_mgr_->getCudaMgr()->freeDeviceMem(buffers_and_descriptor.descriptor.handle);
  }
#endif
}

void QueryBufferManager::destroyResources() {
  slab_address_table_->reset();
  destroyWrapperBuffers();
}

const gfx::BufferWrapper* QueryBufferManager::getSlabAddressTableBuffer() const {
  CHECK(slab_address_table_);
  return slab_address_table_->getTableBuffer();
}

void QueryBufferManager::updateSlabAddressTableAndBuffers() {
#ifdef HAVE_CUDA
  if (!slabsChanged()) {
    return;
  }

  // prepare to (re)build table
  slab_address_table_->reset();

  // destroy existing buffers
  destroyWrapperBuffers();

  // tolerate lack of DataMgr/CudaMgr
  if (!data_mgr_ || !data_mgr_->getCudaMgr()) {
    return;
  }

  // get all the allocations (all GPUs)
  auto const device_memory_allocation_map =
      data_mgr_->getCudaMgr()->getDeviceMemoryAllocationMap().getMap();

  auto& resource_mgr = device_ctx_.getResourceManager();

  // iterate all the allocations
  // should be in ascending cuda_addr order
  for (auto const& [cuda_addr, allocation] : device_memory_allocation_map) {
    // there will be slab and non-slab allocations in the map
    // we only care about slab allocations, and only ones on this GPU
    // only slab allocation changes will trigger this anyway
    if (allocation.device_uuid == device_ctx_.getGpuUUID() && allocation.is_slab) {
      // export this allocation
      int exported_fd = data_mgr_->getCudaMgr()->exportHandle(allocation.handle);
      CHECK(exported_fd);

      // create the wrapper buffer
      gfx::BufferWrapperUqPtr wrapper_buffer;
      try {
        wrapper_buffer =
            resource_mgr.createBuffer("Slab Wrapper",
                                      {gfx::BufferType::kShaderStorageBuffer,
                                       allocation.size,
                                       gfx::BufferUsageBits::kStorageBufferBit |
                                           gfx::BufferUsageBits::kDeviceAddressBit,
                                       gfx::BufferAccessType::kDeviceLocal,
                                       exported_fd});
      } catch (std::exception&) {
        // close the file descriptor before throwing further
        close(exported_fd);

        // reset and destroy all buffers
        slab_address_table_->reset();
        destroyWrapperBuffers();

        // and then...
        throw;
      }

      // get the Vulkan buffer base address
      auto const vulkan_addr = wrapper_buffer->getBuffer().getDeviceAddress();
      CHECK(vulkan_addr);

      // add to table
      slab_address_table_->addEntry(cuda_addr, vulkan_addr);

      // store buffer
      wrapper_buffers_.emplace_back(std::move(wrapper_buffer));
    }
  }

  // finalize the table and update the shared uniform buffer
  slab_address_table_->finalizeAndUpdateBuffer();
#endif
}

void QueryBufferManager::destroyWrapperBuffers() {
  auto& resource_mgr = device_ctx_.getResourceManager();

  // destroy all buffers
  for (auto& wrapper_buffer : wrapper_buffers_) {
    resource_mgr.destroyBuffer(std::move(wrapper_buffer));
  }
  wrapper_buffers_.clear();
}

void QueryBufferManager::slabsChangedCB(const int gpu_id, const bool is_slab) {
  std::lock_guard<std::mutex> lock(slabs_changed_mutex_);
  if (gpu_id == static_cast<int>(device_ctx_.getGpuId()) && is_slab) {
    // slabs on this GPU have changed
    slabs_changed_ = true;
  }
}

bool QueryBufferManager::slabsChanged() {
  std::lock_guard<std::mutex> lock(slabs_changed_mutex_);
  // clear and return whether it was set
  bool changed = slabs_changed_;
  slabs_changed_ = false;
  return changed;
}

}  // namespace QueryRenderer
