#pragma once

#include <array>
#include <string>
#include <utility>

#include "QueryRenderer/JSONRefObject.h"
#include "QueryRenderer/Projections/Types.h"
#include "QueryRenderer/Scales/Types.h"
#include "Utils/RapidJSONUtils.h"

namespace QueryRenderer {

class QueryRendererContext;

class VegaParser {
 public:
  VegaParser(QueryRendererContext& ctx);
  ~VegaParser() = default;

  void parse(const std::string& json_str);

 private:
  using DataEvents = std::array<std::vector<QueryDataTableSQLJSONShPtr>,
                                static_cast<size_t>(RefEventType::kAll)>;
  using ProjectionEvents =
      std::array<std::vector<ProjectionShPtr>, static_cast<size_t>(RefEventType::kAll)>;
  using ScaleEvents =
      std::array<std::vector<ScaleShPtr>, static_cast<size_t>(RefEventType::kAll)>;

  QueryRendererContext& ctx_;

  void parseInternal(const std::string& json_str);

  void parseMetadata(const JSONLocation& root_loc);
  void parseViewRenderOptions(const JSONLocation& root_loc);
  DataEvents parseData(const JSONLocation& root_loc);
  ProjectionEvents parseProjections(const JSONLocation& root_loc);
  ScaleEvents parseScales(const JSONLocation& root_loc);
  void parseMarks(const JSONLocation& root_loc);
};

}  // namespace QueryRenderer
