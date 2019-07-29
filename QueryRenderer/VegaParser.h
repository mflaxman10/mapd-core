#ifndef QUERYRENDERER_VEGAPARSER_H_

#include <string>
#include <utility>

namespace QueryRenderer {

class QueryRendererContext;

class VegaParser {
 public:
  VegaParser(QueryRendererContext& ctx);
  ~VegaParser() = default;

  void parse(const std::string& jsonStr);

 private:
  QueryRendererContext& ctx_;

  void parseInternal(const std::string& jsonStr);
};

}  // namespace QueryRenderer

#define QUERYRENDERER_VEGAPARSER_H_
#endif  // QUERYRENDERER_VEGAPARSER_H_
