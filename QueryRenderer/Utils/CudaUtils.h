#ifndef QUERYRENDERER_CUDAUTILS_H_
#define QUERYRENDERER_CUDAUTILS_H_

#include <string>
#include "../Data/Types.h"
#include "../Interop/Types.h"
#include "../Types.h"

#ifdef HAVE_CUDA
#include <cuda.h>
#include <thrust/device_ptr.h>
#endif

#ifndef __CUDACC__
// if we're doing an nvcc build, avoid going deep through the code base. QueryBuffer.h
// would pull in a lot of query-engine-specific things that isn't necessary for the thrust
// nvcc builds we're doing in render. It really just avoids some NVCC comile warnings
#include "../Interop/QueryBuffer.h"
#endif  // __CUDACC__

#include <GfxDriver/Drivers/GL/Resources/Types.h>
#include <boost/multi_index/hashed_index.hpp>
#include <boost/multi_index/member.hpp>
#include <boost/multi_index_container.hpp>
#include <boost/noncopyable.hpp>

namespace CudaMgr_Namespace {
class CudaMgr;
}

namespace QueryRenderer {

#ifdef __CUDACC__
// if we're doing an nvcc build, forward-declare the cuda handle to avoid
// going deep through the code base
struct CudaHandle;
#endif  // __CUDA_CC__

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
  } catch (::GfxDriver::OutOfGpuMemoryError & err) {                                     \
    LOG(ERROR) << err.what() << " during " << outofmem_errstr << ". " << __FILE__ << ":" \
               << __LINE__;                                                              \
    throw err;                                                                           \
  }

#endif  // HAVE_CUDA

struct CudaMappedBuffers : ::boost::noncopyable {
  struct InputInfo {
    const std::string attrName;
    const SQLTypeInfo typeInfo;
    const ::GfxDriver::GL::GLBufferLayoutShPtr dataLayout;

    InputInfo(const std::string& attr,
              const SQLTypeInfo& ti,
              const ::GfxDriver::GL::GLBufferLayoutShPtr& layout)
        : attrName(attr), typeInfo(ti), dataLayout(layout) {}

    static QueryDataType getTypeFromInputInfo(const InputInfo& input);
  };

  struct InputByAttr {};
  struct InputByLayout {};
  using InputMap = ::boost::multi_index_container<
      InputInfo,
      ::boost::multi_index::indexed_by<
          ::boost::multi_index::hashed_unique<
              ::boost::multi_index::tag<InputByAttr>,
              ::boost::multi_index::
                  member<InputInfo, const std::string, &InputInfo::attrName>>,
          ::boost::multi_index::hashed_non_unique<
              ::boost::multi_index::tag<InputByLayout>,
              ::boost::multi_index::member<InputInfo,
                                           const ::GfxDriver::GL::GLBufferLayoutShPtr,
                                           &InputInfo::dataLayout>>>>;
  using InputMap_by_Input = InputMap::index<InputByAttr>::type;
  using InputMap_by_Layout = InputMap::index<InputByLayout>::type;

  struct BufferInfo : public InputInfo {
    struct BufferData {
#ifdef HAVE_CUDA
      ::thrust::device_ptr<int8_t> thrustDataPtr;
#endif  // HAVE_CUDA
      const size_t numbytes;
      const ::GfxDriver::GL::GLLayoutManagerBuffer* buf;
      const std::shared_ptr<int64_t> invalidKey;
    };

    struct AddNewBufferData {
      AddNewBufferData(const size_t gpuIdx,
#ifdef HAVE_CUDA
                       const ::thrust::device_ptr<int8_t>& thrustPtr,
#endif
                       const size_t bytes,
                       const ::GfxDriver::GL::GLLayoutManagerBuffer* glbuf,
                       const std::shared_ptr<int64_t>& invalidKeyVal)
          : _gpuIdx(gpuIdx)
          , _bufData({
#ifdef HAVE_CUDA
                thrustPtr,
#endif
                bytes,
                glbuf,
                invalidKeyVal}) {
      }

      void operator()(BufferInfo& bufInfo) {
        CHECK(bufInfo.bufferDataMap.find(_gpuIdx) == bufInfo.bufferDataMap.end());
        bufInfo.bufferDataMap.insert({_gpuIdx, _bufData});
      }

     private:
      const size_t _gpuIdx;
      const BufferData _bufData;
    };

    using BufferDataMap = std::map<GpuId, BufferData>;

    BufferDataMap bufferDataMap;

    BufferInfo(const std::string& attr,
               const SQLTypeInfo& ti,
               const ::GfxDriver::GL::GLBufferLayoutShPtr& layout)
        : InputInfo(attr, ti, layout) {}
  };

  struct BufferInfoByAttr {};
  using BufferInfoMap = ::boost::multi_index_container<
      BufferInfo,
      ::boost::multi_index::indexed_by<::boost::multi_index::hashed_unique<
          ::boost::multi_index::tag<BufferInfoByAttr>,
          ::boost::multi_index::
              member<InputInfo, const std::string, &InputInfo::attrName>>>>;
  using BufferInfoMap_by_AttrName = BufferInfoMap::index<BufferInfoByAttr>;

  using CudaBufMap = std::map<size_t, std::unordered_map<QueryBufferShPtr, CudaHandle>>;
  CudaBufMap mapped_buffers;

  CudaMappedBuffers(const CudaMgr_Namespace::CudaMgr* cudaMgr,
                    const RootCache* rootCache);
  ~CudaMappedBuffers();

  BufferInfoMap getCudaBuffersForInputs(const QueryDataTableShPtr& inputDataPtr,
                                        const InputMap& inputs);

 private:
#ifdef HAVE_CUDA
  CUcontext _currCudaCtx;
#endif  // HAVE_CUDA
  const CudaMgr_Namespace::CudaMgr* _cudaMgr;
  const RootCache* _rootCache;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_CUDAUTILS_H_
