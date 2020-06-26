#include "QueryRenderer/RenderSessionMgr.h"

#include "GfxDriver/RenderError.h"
#include "GfxDriver/RenderLogger.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Utils/TimeUtils.h"
#include "Shared/Logger.h"

namespace QueryRenderer {

const std::chrono::milliseconds RenderSessionMgr::max_widget_idle_time_ =
    std::chrono::milliseconds(300000);  // 5 minutes, in ms

RenderSessionMgr::RenderSessionInfo::RenderSessionInfo(
    std::shared_ptr<const RenderSession> renderSession,
    QueryRendererContextUqPtr newContext)
    : render_session(renderSession), render_context(std::move(newContext)) {
  last_render_time = getCurrentTimeMS();
}

RenderSessionMgr::ChangeLastRenderTime::ChangeLastRenderTime() {
  new_time_ = getCurrentTimeMS();
}

void RenderSessionMgr::ChangeLastRenderTime::operator()(
    RenderSessionMgr::RenderSessionInfo& sd) {
  sd.last_render_time = new_time_;
}

RenderSessionMgr::RenderSessionMgr(size_t render_cache_limit)
    : renderer_map_{}
    , active_session_itr_{renderer_map_.end()}
    , render_cache_limit_(render_cache_limit) {
  RUNTIME_EX_ASSERT(render_cache_limit_ > 0,
                    "max concurrent render session limit must be > 0")
}

const RenderSessionMgr::RenderSessionInfo* RenderSessionMgr::validateActiveRenderSession(
    const RenderSession& render_session) const {
  CHECK(active_session_itr_ != renderer_map_.end());
  CHECK(active_session_itr_->render_session);
  CHECK_EQ(*active_session_itr_->render_session, render_session);
  return &(*active_session_itr_);
}

const RenderSessionMgr::RenderSessionInfo* RenderSessionMgr::getActiveSession() const {
  if (active_session_itr_ != renderer_map_.end()) {
    return &(*active_session_itr_);
  }
  return nullptr;
}

const RenderSessionMgr::RenderSessionInfo* RenderSessionMgr::setActiveRenderSession(
    const RenderSession& render_session) const {
  // purge any idle sessions
  if (active_session_itr_ == renderer_map_.end() ||
      render_session != *active_session_itr_->render_session) {
    auto itr = renderer_map_.find(render_session);

    RUNTIME_EX_ASSERT(
        itr != renderer_map_.end(),
        "Render session: " + std::string(render_session) + " does not exist.");

    active_session_itr_ = itr;
    LOG(INFO) << "Active render session " << render_session;
  }

  updateActiveLastRenderTime();
  purgeUnusedRenderSessionsInternal();

  return &(*active_session_itr_);
}

void RenderSessionMgr::updateActiveLastRenderTime() const {
  if (active_session_itr_ == renderer_map_.end()) {
    return;
  }

  renderer_map_.modify(active_session_itr_, ChangeLastRenderTime());

  auto& last_render_time_list = renderer_map_.get<LastRenderTimeTag>();
  auto last_render_time_itr =
      renderer_map_.project<LastRenderTimeTag>(active_session_itr_);

  last_render_time_list.relocate(last_render_time_list.end(), last_render_time_itr);
}

bool RenderSessionMgr::hasSessionId(const SessionId& session_id) const {
  auto& session_id_map = renderer_map_.get<SessionIdTag>();
  return (session_id_map.find(session_id) != session_id_map.end());
}

bool RenderSessionMgr::hasRenderSession(const RenderSession& render_session) const {
  return (renderer_map_.find(render_session) != renderer_map_.end());
}

void RenderSessionMgr::addRenderSession(
    std::shared_ptr<const RenderSession> render_session,
    QueryRendererContextUqPtr context) {
  CHECK(render_session);
  if (renderer_map_.find(*render_session) != renderer_map_.end()) {
    // TODO(scb): should this be an error?
    return;  // render session already exists.
  }

  // Check if the current num of connections is maxed out, NOTE: can only add 1 at a
  // time here
  if (renderer_map_.size() == render_cache_limit_) {
    auto& last_render_time_list = renderer_map_.get<LastRenderTimeTag>();
    auto itr = last_render_time_list.begin();

    if (active_session_itr_ != renderer_map_.end()) {
      auto active_itr = renderer_map_.project<LastRenderTimeTag>(active_session_itr_);

      if (itr == active_itr) {
        // We won't remove the active session if it is the most idle one
        // unless the renderCacheLimit == 1, in which case the
        // active session is forcibly removed.
        // TODO(croot): Should we always remove the active itr?
        if (render_cache_limit_ == 1) {
          clearActiveRenderSession();
        } else {
          itr++;
        }
      }
    }

    CHECK(itr->render_session);
    LOG(INFO) << "QueryRenderManager render session limit reached. Removing longest-idle "
                 "session "
              << *itr->render_session;
    last_render_time_list.erase(itr);
  }

  renderer_map_.emplace(render_session, std::move(context));
}

void RenderSessionMgr::removeSessionId(const SessionId& session_id) {
  auto& session_id_map = renderer_map_.get<SessionIdTag>();

  auto range_itr = session_id_map.equal_range(session_id);
  if (range_itr.first == session_id_map.end()) {
    return;
  }

  if (active_session_itr_ != renderer_map_.end() &&
      session_id == active_session_itr_->getSessionId()) {
    clearActiveRenderSession();
  }

  session_id_map.erase(range_itr.first, range_itr.second);
}

void RenderSessionMgr::clear() {
  renderer_map_.clear();
  clearActiveRenderSession();
}

void RenderSessionMgr::clearActiveRenderSession() {
  if (active_session_itr_ != renderer_map_.end()) {
    active_session_itr_ = renderer_map_.end();
    LOG(INFO) << "Active render session UNSET";
  }
}

void RenderSessionMgr::iterateRenderSessions(
    std::function<void(const RenderSessionInfo&)> callback) {
  for (auto& session : renderer_map_) {
    callback(session);
  }
}

void RenderSessionMgr::purgeUnusedRenderSessionsInternal() const {
  RENDER_LOG_SCOPE();
  std::chrono::milliseconds cutoff_time = getCurrentTimeMS() - max_widget_idle_time_;

  // the currently active itr should not be a purgable
  CHECK(active_session_itr_ == renderer_map_.end() ||
        active_session_itr_->last_render_time >= cutoff_time);

  auto& last_render_time_list = renderer_map_.get<LastRenderTimeTag>();

  int cnt = 0;
  auto itr = last_render_time_list.begin();
  while (itr != last_render_time_list.end() && itr->last_render_time < cutoff_time) {
    cnt++;
    itr++;
  }

  LOG_IF(INFO, cnt > 0) << "QueryRenderManager - purging " << cnt
                        << " idle render sessions.";
  RENDER_LOG() << "purging " << cnt << " idle render sessions";

  last_render_time_list.erase(last_render_time_list.begin(), itr);
}

}  // namespace QueryRenderer
