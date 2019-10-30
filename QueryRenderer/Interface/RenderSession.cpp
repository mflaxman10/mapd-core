#include "RenderSession.h"

#include <Catalog/Catalog.h>
#include <boost/functional/hash.hpp>

namespace QueryRenderer {

const Catalog_Namespace::SessionInfo& RenderSession::getSessionInfo() const {
  CHECK(session_info);
  return *session_info;
}

std::shared_ptr<Catalog_Namespace::SessionInfo const> RenderSession::getSessionInfoPtr()
    const {
  return session_info;
}

SessionId RenderSession::getSessionId() const {
  return (session_info ? session_info->get_session_id() : "");
}
WidgetId RenderSession::getWidgetId() const {
  return widget_id;
}

bool RenderSession::operator==(const RenderSession& other) const {
  return getSessionId() == other.getSessionId() && widget_id == other.widget_id;
}

bool RenderSession::operator!=(const RenderSession& other) const {
  return !operator==(other);
}

RenderSession::operator std::string() const {
  CHECK(session_info);
  return "[" + std::string(*session_info) + ", " + std::to_string(widget_id) + "]";
}

size_t hash_value(const RenderSession& render_session) {
  size_t seed{0};
  ::boost::hash_combine(seed, render_session.session_info->get_session_id());
  ::boost::hash_combine(seed, render_session.widget_id);
  return seed;
}

std::ostream& operator<<(std::ostream& os, const RenderSession& render_session) {
  os << std::string(render_session);
  return os;
}
}  // namespace QueryRenderer
