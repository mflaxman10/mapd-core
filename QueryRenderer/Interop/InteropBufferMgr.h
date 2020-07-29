#pragma once

#ifdef HAVE_CUDA
#include <cuda.h>
#endif

#include <boost/multi_index/hashed_index.hpp>
#include <boost/multi_index/member.hpp>
#include <boost/multi_index_container.hpp>
#include <boost/noncopyable.hpp>

#include "GfxDriver/Drivers/GL/Resources/Types.h"
#include "QueryRenderer/Data/Types.h"
#include "QueryRenderer/Interop/InteropBufferDescriptor.h"
#include "QueryRenderer/Interop/InteropBufferHandle.h"
#include "QueryRenderer/Interop/LayoutAttrInfo.h"
#include "QueryRenderer/Interop/Types.h"
#include "QueryRenderer/Types.h"

namespace CudaMgr_Namespace {
class CudaMgr;
}

namespace QueryRenderer {

class InteropBufferMgr : ::boost::noncopyable {
 public:
  struct InteropBufferAttrInfo : public LayoutAttrInfo {
    using InteropBufferDescriptorMap = std::map<GpuId, InteropBufferDescriptor>;
    InteropBufferDescriptorMap buffer_data_map;

    InteropBufferAttrInfo(const std::string& attr_name,
                          const SQLTypeInfo& type_info,
                          const gfx::BufferLayoutShPtr& buffer_layout)
        : LayoutAttrInfo(attr_name, type_info, buffer_layout) {}
  };

  using InteropBufferAttrSet = ::boost::multi_index_container<
      InteropBufferAttrInfo,
      ::boost::multi_index::indexed_by<::boost::multi_index::hashed_unique<
          ::boost::multi_index::
              member<LayoutAttrInfo, const std::string, &LayoutAttrInfo::attr_name>>>>;

  InteropBufferMgr(const CudaMgr_Namespace::CudaMgr* cuda_mgr,
                   const GlobalRenderContext& global_context);
  ~InteropBufferMgr();

  InteropBufferAttrSet getThrustBuffersForAttrs(
      const QueryDataTableShPtr& source_data_table,
      const LayoutAttrInfoSet& attr_infos);

 private:
#ifdef HAVE_CUDA
  CUcontext curr_cuda_ctx_;
#endif  // HAVE_CUDA
  const CudaMgr_Namespace::CudaMgr* cuda_mgr_;
  const GlobalRenderContext& global_context_;

  struct InteropBufferAttrSetModifier {
    InteropBufferAttrSetModifier(const size_t gpu_idx,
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

    void operator()(InteropBufferAttrInfo& buffer_info) {
      CHECK(buffer_info.buffer_data_map.find(gpu_idx_) ==
            buffer_info.buffer_data_map.end());
      buffer_info.buffer_data_map.insert({gpu_idx_, buffer_data_});
    }

   private:
    const size_t gpu_idx_;
    const InteropBufferDescriptor buffer_data_;
  };

  using LayoutInteropHandleMap =
      std::unordered_map<QueryLayoutBufferShPtr, InteropBufferHandle>;
  using InteropHandleMap = std::map<size_t, LayoutInteropHandleMap>;
  InteropHandleMap mapped_buffers_;
};

}  // namespace QueryRenderer
