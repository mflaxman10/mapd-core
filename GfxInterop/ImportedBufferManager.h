#pragma once

#include <string_view>

#include "CudaMgr/CudaMgr.h"
#include "GfxDriver/Resources/Enums.h"
#include "GfxDriver/Resources/ResourceManager.h"
#include "GfxInterop/BufferMemoryDescriptor.h"

namespace gfx {

class ImportedBufferManager : boost::noncopyable {
 public:
  explicit ImportedBufferManager(DeviceContext& device_ctx,
                                 CudaMgr_Namespace::CudaMgr* cuda_mgr);
  ImportedBufferManager() = delete;
  ~ImportedBufferManager() = default;

  struct BuffersAndDescriptor {
    BufferWrapperUqPtr imported_buffer;
    HostVisibleBufferWrapperUqPtr host_visible_buffer;
    BufferMemoryDescriptor descriptor;
  };

  BuffersAndDescriptor createImportedBuffer(std::string_view resource_tracking_string,
                                            const BufferCreateInfo& create_info);

  void destroyImportedBuffer(BuffersAndDescriptor&& buffer_and_desc);

 private:
  DeviceContext& device_ctx_;
  CudaMgr_Namespace::CudaMgr* cuda_mgr_;
};

}  // namespace gfx
