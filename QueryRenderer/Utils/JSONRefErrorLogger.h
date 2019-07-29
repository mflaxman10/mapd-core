#ifndef QUERYRENDERER_JSONREFERRORLOGGER_H_
#define QUERYRENDERER_JSONREFERRORLOGGER_H_

#include <GfxDriver/RenderError.h>
#include <rapidjson/document.h>
#include <rapidjson/pointer.h>

namespace QueryRenderer {

struct RenderSession;
class QueryRendererContext;
class JSONRefObject;
class JSONLocation;

struct JSONRefErrorLogger : public ::GfxDriver::RenderErrorLogger {
  const RenderSession& session;
  const rapidjson::Pointer& json_path;
  const std::string err_str;

  explicit JSONRefErrorLogger(const JSONRefObject& obj, std::string&& in_err_str);
  explicit JSONRefErrorLogger(const JSONLocation& loc, std::string&& in_err_str);
  explicit JSONRefErrorLogger(const RenderSession& in_session,
                              const rapidjson::Pointer& in_json_path,
                              std::string&& in_err_str);

  std::string getLogMsg() const final;
  std::string getExceptionMsg() const final;
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_JSONREFERRORLOGGER_H_
