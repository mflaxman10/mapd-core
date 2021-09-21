#pragma once

#include <chrono>
#include <functional>
#include <memory>

#include <boost/multi_index/hashed_index.hpp>
#include <boost/multi_index/mem_fun.hpp>
#include <boost/multi_index/ordered_index.hpp>
#include <boost/multi_index/sequenced_index.hpp>
#include <boost/multi_index_container.hpp>

#include "QueryRenderer/Interface/RenderSessionKey.h"
#include "QueryRenderer/RenderSession.h"
#include "QueryRenderer/Types.h"

namespace QueryRenderer {
class RenderSessionMgr {
 public:
  RenderSessionMgr() = delete;
  explicit RenderSessionMgr(size_t render_cache_limit);

  const RenderSession& getRenderSession(const RenderSessionKey& render_session_key) const;
  void updateLastRenderTime(const RenderSessionKey& render_session_key) const;
  void iterateRenderSessions(std::function<void(const RenderSession&)> callback);

  bool hasRenderSession(const RenderSessionKey& render_session_key) const;
  const RenderSession& addRenderSession(
      std::shared_ptr<Catalog_Namespace::SessionInfo> session_info,
      const WidgetId widget_id);
  void setRenderSessionContext(const RenderSessionKey& render_session_key,
                               QueryRendererContextUqPtr&& context);
  void removeSessionId(const SessionId& session_id);

  void clear();

  void purgeUnusedRenderSessions() const;

 private:
  struct SessionIdTag {};
  struct RenderSessionTag {};
  struct LastRenderTimeTag {};

  struct ChangeLastRenderTime {
    ChangeLastRenderTime();
    void operator()(RenderSession& render_session);

   private:
    std::chrono::milliseconds new_time_;
  };

  struct SetRendererContext {
    SetRendererContext(QueryRendererContextUqPtr&& context);
    void operator()(RenderSession& render_session);

   private:
    QueryRendererContextUqPtr context_;
  };

  using RendererMap = ::boost::multi_index_container<
      RenderSession,
      ::boost::multi_index::indexed_by<
          ::boost::multi_index::hashed_unique<
              ::boost::multi_index::tag<RenderSessionTag>,
              ::boost::multi_index::const_mem_fun<RenderSession,
                                                  const RenderSessionKey&,
                                                  &RenderSession::getKey>>,

          ::boost::multi_index::ordered_non_unique<
              ::boost::multi_index::tag<SessionIdTag>,
              ::boost::multi_index::
                  const_mem_fun<RenderSession, SessionId, &RenderSession::getSessionId>>,

          ::boost::multi_index::sequenced<::boost::multi_index::tag<LastRenderTimeTag>>>>;

  using RendererMap_by_UserId = RendererMap::index<SessionIdTag>::type;
  using RendererMap_by_LastRenderTime = RendererMap::index<LastRenderTimeTag>::type;

  mutable RendererMap renderer_map_;
  const size_t render_cache_limit_;
  static const std::chrono::milliseconds max_widget_idle_time_;
};

}  // namespace QueryRenderer
