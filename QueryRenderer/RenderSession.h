#pragma once

#include <chrono>
#include <memory>

#include "QueryRenderer/QueryRendererContext.h"

namespace QueryRenderer {

class RenderSession {
 public:
  RenderSession(std::shared_ptr<Catalog_Namespace::SessionInfo> session_info,
                const WidgetId widget_id);

  const RenderSessionKey& getKey() const;
  SessionId getSessionId() const;
  WidgetId getWidgetId() const;
  QueryRendererContext& getRenderContext() const;
  std::chrono::milliseconds getLastRenderTime() const;

 private:
  const RenderSessionKey key_;
  QueryRendererContextUqPtr render_context_;
  std::chrono::milliseconds last_render_time_;

  friend class RenderSessionMgr;
};

}  // namespace QueryRenderer
