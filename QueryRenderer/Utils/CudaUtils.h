#pragma once

#include <string>

#ifdef HAVE_CUDA
#include <cuda.h>
#include <thrust/device_ptr.h>
#endif

#include <boost/multi_index/hashed_index.hpp>
#include <boost/multi_index/member.hpp>
#include <boost/multi_index_container.hpp>
#include <boost/noncopyable.hpp>

#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "QueryRenderer/Data/Types.h"
#include "QueryRenderer/Interop/InteropBufferHandle.h"
#include "QueryRenderer/Interop/Types.h"
#include "QueryRenderer/Types.h"

namespace CudaMgr_Namespace {
class CudaMgr;
}

namespace QueryRenderer {

#ifdef HAVE_CUDA

void checkRenderCudaErrors(const CUresult result,
                           const GpuId gpuId,
                           const char* filename,
                           const int lineno);

#define CHECK_RENDER_CUDA_ERRORS(result, gpuid) \
  ::QueryRenderer::checkRenderCudaErrors(result, gpuid, __FILE__, __LINE__);

#define CHECK_RENDER_CUDA_ERRORS_MEMCHECK(result, gpuid, outofmem_errstr)                \
  try {                                                                                  \
    checkRenderCudaErrors(result, gpuid, __FILE__, __LINE__);                            \
  } catch (gfx::OutOfGpuMemoryError & err) {                                             \
    LOG(ERROR) << err.what() << " during " << outofmem_errstr << ". " << __FILE__ << ":" \
               << __LINE__;                                                              \
    throw err;                                                                           \
  }

#endif  // HAVE_CUDA

class ThrustInteropBufferMgr : ::boost::noncopyable {
 public:
  struct LayoutAttrInfo {
    const std::string attr_name;
    const SQLTypeInfo type_info;
    const gfx::BufferLayoutShPtr buffer_layout;

    LayoutAttrInfo(const std::string& in_attr_name,
                   const SQLTypeInfo& in_type_info,
                   const gfx::BufferLayoutShPtr& in_buffer_layout)
        : attr_name(in_attr_name)
        , type_info(in_type_info)
        , buffer_layout(in_buffer_layout) {}

    static QueryDataType getTypeFromLayoutAttr(const LayoutAttrInfo& attr_info);
  };

  // NOTE: this could be a std::unordered_set in c++20 when "equivalent" key
  // comparisons become available
  using LayoutAttrInfoSet = ::boost::multi_index_container<
      LayoutAttrInfo,
      ::boost::multi_index::indexed_by<::boost::multi_index::hashed_unique<
          ::boost::multi_index::
              member<LayoutAttrInfo, const std::string, &LayoutAttrInfo::attr_name>>>>;

  struct ThrustBufferAttrInfo : public LayoutAttrInfo {
    struct ThrustBufferDescriptor {
#ifdef HAVE_CUDA
      ::thrust::device_ptr<int8_t> thrust_data_ptr;
#endif  // HAVE_CUDA
      const uint64_t num_bytes;
      const gfx::LayoutBuffer* layout_buffer;
      const std::shared_ptr<int64_t> invalid_key;
    };

    struct ThrustBufferDescriptorCreator {
      ThrustBufferDescriptorCreator(const size_t gpu_idx,
#ifdef HAVE_CUDA
                                    const ::thrust::device_ptr<int8_t>& thrust_data_ptr,
#endif
                                    const uint64_t num_bytes,
                                    const gfx::LayoutBuffer* layout_buffer,
                                    const std::shared_ptr<int64_t>& invalid_key)
          : gpu_idx_(gpu_idx)
          , buffer_data_({
#ifdef HAVE_CUDA
                thrust_data_ptr,
#endif
                num_bytes,
                layout_buffer,
                invalid_key}) {
      }

      void operator()(ThrustBufferAttrInfo& buffer_info) {
        CHECK(buffer_info.buffer_data_map.find(gpu_idx_) ==
              buffer_info.buffer_data_map.end());
        buffer_info.buffer_data_map.insert({gpu_idx_, buffer_data_});
      }

     private:
      const size_t gpu_idx_;
      const ThrustBufferDescriptor buffer_data_;
    };

    using BufferDataMap = std::map<GpuId, ThrustBufferDescriptor>;
    BufferDataMap buffer_data_map;

    ThrustBufferAttrInfo(const std::string& attr_name,
                         const SQLTypeInfo& type_info,
                         const gfx::BufferLayoutShPtr& buffer_layout)
        : LayoutAttrInfo(attr_name, type_info, buffer_layout) {}
  };

  using ThrustInteropBufferSet = ::boost::multi_index_container<
      ThrustBufferAttrInfo,
      ::boost::multi_index::indexed_by<::boost::multi_index::hashed_unique<
          ::boost::multi_index::
              member<LayoutAttrInfo, const std::string, &LayoutAttrInfo::attr_name>>>>;

  ThrustInteropBufferMgr(const CudaMgr_Namespace::CudaMgr* cuda_mgr,
                         const GlobalRenderContext& global_context);
  ~ThrustInteropBufferMgr();

  ThrustInteropBufferSet getThrustBuffersForAttrs(
      const QueryDataTableShPtr& source_data_table,
      const LayoutAttrInfoSet& attr_infos);

 private:
#ifdef HAVE_CUDA
  CUcontext curr_cuda_ctx_;
#endif  // HAVE_CUDA
  const CudaMgr_Namespace::CudaMgr* cuda_mgr_;
  const GlobalRenderContext& global_context_;

  using LayoutInteropHandleMap =
      std::unordered_map<QueryLayoutBufferShPtr, InteropBufferHandle>;
  using InteropHandleMap = std::map<size_t, LayoutInteropHandleMap>;
  InteropHandleMap mapped_buffers_;
};

}  // namespace QueryRenderer
