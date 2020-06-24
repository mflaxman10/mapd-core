#pragma once

#include <chrono>
#include <functional>
#include <memory>

#include <boost/multi_index/hashed_index.hpp>
#include <boost/multi_index/mem_fun.hpp>
#include <boost/multi_index/ordered_index.hpp>
#include <boost/multi_index/sequenced_index.hpp>
#include <boost/multi_index_container.hpp>

#include "QueryRenderer/Interface/RenderSession.h"
#include "QueryRenderer/Types.h"

namespace QueryRenderer {
class RenderSessionMgr {
 public:
  struct RenderSessionInfo {
    const std::shared_ptr<const RenderSession> render_session;
    QueryRendererContextUqPtr render_context;
    std::chrono::milliseconds last_render_time;

    const RenderSession& getRenderSession() const { return *render_session; }
    SessionId getSessionId() const { return render_session->getSessionId(); }
    WidgetId getWidgetId() const { return render_session->getWidgetId(); }

    RenderSessionInfo(std::shared_ptr<const RenderSession> render_session,
                      QueryRendererContextUqPtr new_context);
  };

  RenderSessionMgr() = delete;
  explicit RenderSessionMgr(size_t render_cache_limit);

  const RenderSessionInfo* getActiveSession() const;
  const RenderSessionInfo* validateActiveRenderSession(
      const RenderSession& render_session) const;
  const RenderSessionInfo* setActiveRenderSession(
      const RenderSession& render_session) const;
  void updateActiveLastRenderTime() const;
  void iterateRenderSessions(std::function<void(const RenderSessionInfo&)> callback);

  bool hasSessionId(const SessionId& session_id) const;
  bool hasRenderSession(const RenderSession& render_session) const;
  void addRenderSession(std::shared_ptr<const RenderSession> render_session,
                        QueryRendererContextUqPtr context);
  void removeSessionId(const SessionId& session_id);

  void clear();

 private:
  struct SessionIdTag {};
  struct RenderSessionTag {};
  struct LastRenderTimeTag {};

  struct ChangeLastRenderTime {
    ChangeLastRenderTime();
    void operator()(RenderSessionInfo& sd);

   private:
    std::chrono::milliseconds new_time_;
  };

  using RendererMap = ::boost::multi_index_container<
      RenderSessionInfo,
      ::boost::multi_index::indexed_by<
          ::boost::multi_index::hashed_unique<
              ::boost::multi_index::tag<RenderSessionTag>,
              ::boost::multi_index::const_mem_fun<RenderSessionInfo,
                                                  const RenderSession&,
                                                  &RenderSessionInfo::getRenderSession>>,

          ::boost::multi_index::ordered_non_unique<
              ::boost::multi_index::tag<SessionIdTag>,
              ::boost::multi_index::const_mem_fun<RenderSessionInfo,
                                                  SessionId,
                                                  &RenderSessionInfo::getSessionId>>,

          ::boost::multi_index::sequenced<::boost::multi_index::tag<LastRenderTimeTag>>>>;

  using RendererMap_by_UserId = RendererMap::index<SessionIdTag>::type;
  using RendererMap_by_LastRenderTime = RendererMap::index<LastRenderTimeTag>::type;

  mutable RendererMap renderer_map_;
  mutable RendererMap::iterator active_session_itr_;
  const size_t render_cache_limit_;
  static const std::chrono::milliseconds max_widget_idle_time_;

  void clearActiveRenderSession();
  void purgeUnusedRenderSessionsInternal() const;

  void addRenderSession(std::shared_ptr<const RenderSession> render_session,
                        bool do_hit_test = false,
                        bool do_depth_test = false);
};

}  // namespace QueryRenderer
