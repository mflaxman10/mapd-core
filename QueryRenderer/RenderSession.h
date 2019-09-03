#ifndef QUERYRENDERER_RENDERSESSION_H_
#define QUERYRENDERER_RENDERSESSION_H_

#include <memory>

namespace Catalog_Namespace {
class SessionInfo;
}

namespace QueryRenderer {

using SessionId = std::string;
using WidgetId = int;

struct RenderSession {
  const std::shared_ptr<Catalog_Namespace::SessionInfo const> session_info;
  const WidgetId widget_id;

  explicit RenderSession(
      const std::shared_ptr<Catalog_Namespace::SessionInfo const> in_session_info,
      const WidgetId in_widget_id)
      : session_info(in_session_info), widget_id(in_widget_id) {}

  const Catalog_Namespace::SessionInfo& getSessionInfo() const;
  std::shared_ptr<Catalog_Namespace::SessionInfo const> getSessionInfoPtr() const;
  SessionId getSessionId() const;
  WidgetId getWidgetId() const;
  bool operator==(const RenderSession& other) const;
  bool operator!=(const RenderSession& other) const;
  operator std::string() const;
};

size_t hash_value(const RenderSession& render_session);

std::ostream& operator<<(std::ostream& os, const RenderSession& render_session);

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_RENDERSESSION_H_
