#ifndef QUERYRENDERER_RENDERING_TYPES_H_
#define QUERYRENDERER_RENDERING_TYPES_H_

#include <GfxDriver/Types.h>
#include <functional>
#include <memory>
#include <set>
#include "../Scales/Types.h"
#include "../Types.h"

namespace QueryRenderer {

class QueryFramebuffer;
using QueryFramebufferUqPtr = std::unique_ptr<QueryFramebuffer>;
using QueryFramebufferShPtr = std::shared_ptr<QueryFramebuffer>;

template <typename T>
class QueryIdMapPixelBuffer;

using QueryIdMapPixelBufferUIntShPtr =
    std::shared_ptr<QueryIdMapPixelBuffer<unsigned int>>;
using QueryIdMapPixelBufferUIntWkPtr = std::weak_ptr<QueryIdMapPixelBuffer<unsigned int>>;
using QueryIdMapPixelBufferIntShPtr = std::shared_ptr<QueryIdMapPixelBuffer<int>>;
using QueryIdMapPixelBufferIntWkPtr = std::weak_ptr<QueryIdMapPixelBuffer<int>>;

template <typename T>
class QueryIdMapPboPool;
using QueryIdMapPboPoolUInt = QueryIdMapPboPool<uint32_t>;
using QueryIdMapPboPoolInt = QueryIdMapPboPool<int32_t>;
using QueryIdMapPboPoolUIntUqPtr = std::unique_ptr<QueryIdMapPboPoolUInt>;
using QueryIdMapPboPoolIntUqPtr = std::unique_ptr<QueryIdMapPboPoolInt>;

class QueryAccumTxPool;
using QueryAccumTxPoolUqPtr = std::unique_ptr<QueryAccumTxPool>;

class QueryRenderCompositor;
using QueryRenderCompositorShPtr = std::shared_ptr<QueryRenderCompositor>;
using QueryRenderCompositorWkPtr = std::weak_ptr<QueryRenderCompositor>;

class QueryRenderSMAAPass;
using QueryRenderSMAAPassUqPtr = std::unique_ptr<QueryRenderSMAAPass>;

class DistributedRenderBufferCompositor;
using DistributedRenderBufferCompositorShPtr =
    std::shared_ptr<DistributedRenderBufferCompositor>;

using PerPassGpuCBFunc = std::function<void(const ::GfxDriver::DeviceContext&,
                                            QueryFramebuffer&,
                                            const size_t,
                                            const size_t,
                                            const bool,
                                            const bool,
                                            const int,
                                            ScaleShPtr&,
                                            const int)>;

using PassCompleteCBFunc = std::function<void(const std::set<GpuId>&,
                                              const std::set<GpuId>&,
                                              const size_t,
                                              const size_t,
                                              const bool,
                                              const bool,
                                              const int,
                                              ScaleShPtr&)>;

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_RENDERING_TYPES_H_
