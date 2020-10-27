#pragma once

#include <unordered_map>
#include <unordered_set>

#include <cuda.h>

#include "GfxInterop/InteropMapper/InteropMapper.h"

namespace gfx {

class CudaGLInteropMapper : public InteropMapper {
 public:
  explicit CudaGLInteropMapper(resource_ptr<BufferWrapper>&& source_buffer);
  CudaGLInteropMapper() = delete;
  ~CudaGLInteropMapper() override;

  static constexpr void modifySourceBufferCreateInfo(BufferCreateInfo& create_info) {
    create_info.access_type = BufferAccessType::kExternalApi;
    create_info.access_freq = BufferAccessFreq::kDynamic;
  }

 private:
  CUcontext cuda_resource_ctx_;
  CUgraphicsResource cuda_gfx_resource_;

  void initCudaGraphicsResource();

  InteropMappedBufferDescriptor mapImpl() override;
  void unmapImpl() noexcept override;
};

}  // namespace gfx
