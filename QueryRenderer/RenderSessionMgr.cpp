#include "QueryRenderer/RenderSessionMgr.h"

#include "GfxDriver/RenderError.h"
#include "GfxDriver/RenderLogger.h"
#include "Logger/Logger.h"
#include "QueryRenderer/QueryRendererContext.h"
#include "QueryRenderer/Utils/TimeUtils.h"

namespace QueryRenderer {

const std::chrono::milliseconds RenderSessionMgr::max_widget_idle_time_ =
    std::chrono::milliseconds(300000);  // 5 minutes, in ms

RenderSessionMgr::RenderSessionInfo::RenderSessionInfo(
    std::shared_ptr<const RenderSession> render_session,
    QueryRendererContextUqPtr new_context)
    : render_session{render_session}, render_context{std::move(new_context)} {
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
    : renderer_map_{}, render_cache_limit_{render_cache_limit} {
  RUNTIME_EX_ASSERT(render_cache_limit_ > 0,
                    "max concurrent render session limit must be > 0")
}

const RenderSessionMgr::RenderSessionInfo* RenderSessionMgr::getRenderSessionInfo(
    const RenderSession& render_session) const {
  auto itr = renderer_map_.find(render_session);
  CHECK(itr != renderer_map_.end());
  auto const* rsi = &(*itr);
  CHECK(rsi->render_context);
  return rsi;
}

void RenderSessionMgr::updateLastRenderTime(const RenderSession& render_session) const {
  auto itr = renderer_map_.find(render_session);
  CHECK(itr != renderer_map_.end());

  renderer_map_.modify(itr, ChangeLastRenderTime());

  auto& last_render_time_list = renderer_map_.get<LastRenderTimeTag>();
  auto last_render_time_itr = renderer_map_.project<LastRenderTimeTag>(itr);

  last_render_time_list.relocate(last_render_time_list.end(), last_render_time_itr);
}

bool RenderSessionMgr::hasRenderSession(const RenderSession& render_session) const {
  return (renderer_map_.find(render_session) != renderer_map_.end());
}

void RenderSessionMgr::addRenderSession(
    std::shared_ptr<const RenderSession>&& render_session,
    QueryRendererContextUqPtr context) {
  CHECK(render_session);
  CHECK(renderer_map_.find(*render_session) == renderer_map_.end())
      << "RenderSession already exists";

  // Check if the current num of connections is maxed out, NOTE: can only add 1 at a
  // time here
  if (renderer_map_.size() == render_cache_limit_) {
    auto& last_render_time_list = renderer_map_.get<LastRenderTimeTag>();
    auto itr = last_render_time_list.begin();
    CHECK(itr->render_session);
    LOG(INFO) << "QueryRenderManager render session limit reached. Removing longest-idle "
                 "session "
              << *itr->render_session;
    last_render_time_list.erase(itr);
  }

  renderer_map_.emplace(std::move(render_session), std::move(context));
}

void RenderSessionMgr::removeSessionId(const SessionId& session_id) {
  auto& session_id_map = renderer_map_.get<SessionIdTag>();

  auto range_itr = session_id_map.equal_range(session_id);
  if (range_itr.first == session_id_map.end()) {
    return;
  }

  session_id_map.erase(range_itr.first, range_itr.second);
}

void RenderSessionMgr::clear() {
  renderer_map_.clear();
}

void RenderSessionMgr::iterateRenderSessions(
    std::function<void(const RenderSessionInfo&)> callback) {
  for (auto& session : renderer_map_) {
    callback(session);
  }
}

void RenderSessionMgr::purgeUnusedRenderSessions() const {
  RENDER_LOG_SCOPE();
  std::chrono::milliseconds cutoff_time = getCurrentTimeMS() - max_widget_idle_time_;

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
