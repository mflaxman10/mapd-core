#ifndef QUERYRENDERER_RENDERING_TYPES_H_
#define QUERYRENDERER_RENDERING_TYPES_H_

#include "../Scales/Types.h"
#include "../Types.h"
#include <set>
#include <memory>
#include <functional>
#include <Rendering/Renderer/GL/Types.h>

namespace QueryRenderer {

class QueryFramebuffer;
typedef std::unique_ptr<QueryFramebuffer> QueryFramebufferUqPtr;
typedef std::shared_ptr<QueryFramebuffer> QueryFramebufferShPtr;

template <typename T>
class QueryIdMapPixelBuffer;

typedef std::shared_ptr<QueryIdMapPixelBuffer<unsigned int>> QueryIdMapPixelBufferUIntShPtr;
typedef std::weak_ptr<QueryIdMapPixelBuffer<unsigned int>> QueryIdMapPixelBufferUIntWkPtr;
typedef std::shared_ptr<QueryIdMapPixelBuffer<int>> QueryIdMapPixelBufferIntShPtr;
typedef std::weak_ptr<QueryIdMapPixelBuffer<int>> QueryIdMapPixelBufferIntWkPtr;

template <typename T>
class QueryIdMapPboPool;

typedef std::shared_ptr<QueryIdMapPboPool<unsigned int>> QueryIdMapPboPoolUIntShPtr;
typedef std::shared_ptr<QueryIdMapPboPool<int>> QueryIdMapPboPoolIntShPtr;

class QueryAccumTxPool;
typedef std::shared_ptr<QueryAccumTxPool> QueryAccumTxPoolShPtr;

class QueryRenderCompositor;
typedef std::shared_ptr<QueryRenderCompositor> QueryRenderCompositorShPtr;

class QueryRenderSMAAPass;
typedef std::shared_ptr<QueryRenderSMAAPass> QueryRenderSMAAPassShPtr;

class QueryRenderUnpremultiplyPass;
typedef std::shared_ptr<QueryRenderUnpremultiplyPass> QueryRenderUnpremultiplyPassShPtr;

class DistributedRenderBufferCompositor;
typedef std::shared_ptr<DistributedRenderBufferCompositor> DistributedRenderBufferCompositorShPtr;

typedef std::function<void(::Rendering::GL::GLRenderer*,
                           QueryFramebufferShPtr&,
                           const size_t,
                           const size_t,
                           const bool,
                           const bool,
                           const int,
                           ScaleShPtr&,
                           const int)>
    PerPassGpuCBFunc;

typedef std::function<void(const std::set<GpuId>&,
                           const std::set<GpuId>&,
                           const size_t,
                           const size_t,
                           const bool,
                           const bool,
                           const int,
                           ScaleShPtr&)>
    PassCompleteCBFunc;

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_RENDERING_TYPES_H_
