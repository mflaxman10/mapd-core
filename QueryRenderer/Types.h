#ifndef QUERYRENDERER_TYPES_H_
#define QUERYRENDERER_TYPES_H_

#include <memory>

namespace QueryRenderer {

using GpuId = uint32_t;

struct PngData;

struct UserWidgetIdPair {
  const std::string userId;
  const int widgetId;

  UserWidgetIdPair(const std::string& userId, int widgetId)
      : userId(userId), widgetId(widgetId) {}
};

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

std::string to_string(const UserWidgetIdPair& value);

}  // namespace QueryRenderer

std::ostream& operator<<(std::ostream& os, const QueryRenderer::UserWidgetIdPair& value);

#endif  // QUERYRENDERER_TYPES_H_
