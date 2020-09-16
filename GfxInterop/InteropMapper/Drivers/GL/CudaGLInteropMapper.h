#pragma once

#ifdef HAVE_CUDA
#ifdef OMNISCI_GL
#include <unordered_map>
#include <unordered_set>

#include <cuda.h>

#include "GfxInterop/InteropMapper/InteropMapper.h"

namespace gfx {

class CudaGLInteropMapper : public InteropMapper {
 public:
  explicit CudaGLInteropMapper(BufferWrapper& source_buffer);
  CudaGLInteropMapper() = delete;
  ~CudaGLInteropMapper() override;

  static constexpr std::pair<BufferAccessType, BufferAccessFreq>
  generateSourceBufferAccessFlags() {
    return std::make_pair(BufferAccessType::kDeviceLocal, BufferAccessFreq::kDynamic);
  }

 private:
  CUcontext cuda_resource_ctx_;
  CUgraphicsResource cuda_gfx_resource_;

  void initCudaGraphicsResource();

  InteropMappedBufferDescriptor mapImpl() override;
  void unmapImpl() noexcept override;
};

}  // namespace gfx

#endif  // OMNISCI_GL
#endif  // HAVE_CUDA
