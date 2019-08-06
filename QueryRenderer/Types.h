#ifndef QUERYRENDERER_TYPES_H_
#define QUERYRENDERER_TYPES_H_

#include <boost/optional.hpp>
#include <memory>

namespace QueryRenderer {

template <typename T>
using OptionalT = ::boost::optional<T>;

using OptionalStr = OptionalT<std::string>;

using GpuId = uint32_t;

struct PngData;

struct RenderSession;

class RootPerGpuData;
using RootPerGpuDataUqPtr = std::unique_ptr<RootPerGpuData>;

class QueryRenderManager;

struct QueryDataLayout;
using QueryDataLayoutShPtr = std::shared_ptr<QueryDataLayout>;

class QueryRenderer;
using QueryRendererUqPtr = std::unique_ptr<QueryRenderer>;

class QueryRendererContext;
using QueryRendererContextUqPtr = std::unique_ptr<QueryRendererContext>;

class GlobalRenderContext;

struct RowIdHitTestOffsetData;
struct QueryResultCacheItem;
using QueryResultCacheItemShPtr = std::shared_ptr<QueryResultCacheItem>;

class HitTestBuffers;
using HitTestBuffersUqPtr = std::unique_ptr<HitTestBuffers>;

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_TYPES_H_
