#ifndef QUERYRENDERER_JSONREFERRORLOGGER_H_
#define QUERYRENDERER_JSONREFERRORLOGGER_H_

#include <GfxDriver/RenderError.h>
#include <rapidjson/pointer.h>

namespace QueryRenderer {

class QueryRendererContext;
class JSONRefObject;

struct JSONRefErrorLogger : public ::GfxDriver::RenderErrorLogger {
  const rapidjson::Pointer& json_path;
  const QueryRendererContext* const ctx;
  const std::string err_str;

  JSONRefErrorLogger(const JSONRefObject& obj, std::string&& in_err_str);

  std::string getLogMsg() const final;

  std::string getExceptionMsg() const final;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_JSONREFERRORLOGGER_H_
