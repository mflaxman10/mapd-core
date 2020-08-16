#pragma once

#include <string>
#include <utility>

namespace QueryRenderer {

class QueryRendererContext;

class VegaParser {
 public:
  VegaParser(QueryRendererContext& ctx);
  ~VegaParser() = default;

  void parse(const std::string& json_str);

 private:
  QueryRendererContext& ctx_;

  void parseInternal(const std::string& json_str);
};

}  // namespace QueryRenderer
