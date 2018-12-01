#ifndef QUERYRENDERER_TYPES_H_
#define QUERYRENDERER_TYPES_H_

#include <memory>

namespace QueryRenderer {

using GpuId = uint32_t;

struct PngData;

struct RootPerGpuData;
using RootPerGpuDataWkPtr = std::weak_ptr<RootPerGpuData>;
using RootPerGpuDataShPtr = std::shared_ptr<RootPerGpuData>;

class QueryRenderManager;

struct QueryDataLayout;
using QueryDataLayoutShPtr = std::shared_ptr<QueryDataLayout>;

class QueryRenderer;
using QueryRendererUqPtr = std::unique_ptr<QueryRenderer>;

class QueryRendererContext;
using QueryRendererContextShPtr = std::shared_ptr<QueryRendererContext>;

struct RootCache;
using RootCacheShPtr = std::shared_ptr<RootCache>;

struct NonProjectionRenderQueryCache;
using NPRQueryCacheShPtr = std::shared_ptr<NonProjectionRenderQueryCache>;

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_TYPES_H_
