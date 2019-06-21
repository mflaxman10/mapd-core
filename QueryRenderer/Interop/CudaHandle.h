#ifndef QUERYRENDERER_INTEROP_CUDAHANDLE_H_
#define QUERYRENDERER_INTEROP_CUDAHANDLE_H_

#include <cstdint>

namespace QueryRenderer {

struct CudaHandle {
  void* handle;
  uint64_t numBytes;
  bool mapped;

  CudaHandle() : handle(nullptr), numBytes(0), mapped(false) {}
  explicit CudaHandle(void* handle, const uint64_t numBytes, const bool mapped)
      : handle(handle), numBytes(numBytes), mapped(mapped) {}
};

struct PolyCudaHandles {
  CudaHandle verts;
  CudaHandle lineDrawStruct;
  CudaHandle polyDrawStruct;
  CudaHandle boundsDrawStruct;
  CudaHandle perRowData;
};

struct LineCudaHandles {
  CudaHandle verts;
  CudaHandle lineDrawStruct;
  CudaHandle perRowData;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_INTEROP_CUDAHANDLE_H_
