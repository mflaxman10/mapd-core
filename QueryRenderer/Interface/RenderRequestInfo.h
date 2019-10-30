#pragma once

#include <boost/variant.hpp>

#include "QueryRenderer/Interface/Distributed/RawRenderData.h"

namespace QueryRenderer {

struct RenderRequestInfo {
  using RenderOutput = boost::variant<std::string, RawRenderData>;

  RenderOutput renderData = "";
  int64_t total_execution_time_ms = 0;
  int64_t total_render_time_ms = 0;
};

}  // namespace QueryRenderer
