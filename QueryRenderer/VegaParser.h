#ifndef QUERYRENDERER_VEGAPARSER_H_

#include <string>
#include <utility>

namespace QueryRenderer {

class QueryRendererContext;

class VegaParser {
 public:
  VegaParser(QueryRendererContext& ctx);
  ~VegaParser() = default;

  void parse(const std::string& configJSON, bool forceUpdate);

  VegaParser() = delete;
  VegaParser(const VegaParser&) = delete;
  VegaParser& operator=(const VegaParser&) = delete;

 private:
  QueryRendererContext& ctx_;
};

}  // namespace QueryRenderer

#define QUERYRENDERER_VEGAPARSER_H_
#endif  // QUERYRENDERER_VEGAPARSER_H_
