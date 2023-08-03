#pragma once

#include <string_view>
#include <vector>

#include "DataMgr/DataMgr.h"
#include "GfxDriver/Resources/Enums.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxInterop/BufferMemoryDescriptor.h"
#include "QueryRenderer/SlabAddressTable.h"

namespace QueryRenderer {

class QueryBufferManager : boost::noncopyable {
 public:
  explicit QueryBufferManager(gfx::DeviceContext& device_ctx,
                              Data_Namespace::DataMgr* data_mgr);
  QueryBufferManager() = delete;
  ~QueryBufferManager();

  struct BuffersAndDescriptor {
    gfx::BufferWrapperUqPtr imported_buffer;
    gfx::HostVisibleBufferWrapperUqPtr host_visible_buffer;
    gfx::BufferMemoryDescriptor descriptor;
  };

  BuffersAndDescriptor createImportedBuffer(std::string_view resource_tracking_string,
                                            const gfx::BufferCreateInfo& create_info);

  void destroyImportedBuffer(BuffersAndDescriptor&& buffer_and_desc);

  void destroyResources();

  const gfx::BufferWrapper* getSlabAddressTableBuffer() const;
  void updateSlabAddressTableAndBuffers();

  void slabsChangedCB(const int gpu_id, const bool is_slab);

 private:
  gfx::DeviceContext& device_ctx_;
  Data_Namespace::DataMgr* data_mgr_;

  std::unique_ptr<SlabAddressTable> slab_address_table_;
  std::vector<gfx::BufferWrapperUqPtr> wrapper_buffers_;

  std::mutex slabs_changed_mutex_;
  bool slabs_changed_;
  uint32_t slabs_changed_cbid_;

  void destroyWrapperBuffers();
  bool slabsChanged();
};

}  // namespace QueryRenderer
