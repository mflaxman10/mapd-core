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

class RootPerGpuData;
using RootPerGpuDataUqPtr = std::unique_ptr<RootPerGpuData>;

class QueryRenderManager;

struct QueryDataLayout;
using QueryDataLayoutShPtr = std::shared_ptr<QueryDataLayout>;

class QueryRenderer;
using QueryRendererUqPtr = std::unique_ptr<QueryRenderer>;

class QueryRendererContext;
using QueryRendererContextShPtr = std::shared_ptr<QueryRendererContext>;

class RootCache;

struct NonProjectionRenderQueryCache;
using NPRQueryCacheShPtr = std::shared_ptr<NonProjectionRenderQueryCache>;

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_TYPES_H_
