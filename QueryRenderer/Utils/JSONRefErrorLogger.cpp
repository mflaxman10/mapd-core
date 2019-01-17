#include "JSONRefErrorLogger.h"
#include "../JSONRefObject.h"
#include "../QueryRendererContext.h"
#include "../RenderSession.h"
#include "RapidJSONUtils.h"

namespace QueryRenderer {

namespace {
constexpr bool enable_logging = true;
constexpr const char json_err_str_prefix[] = "JSON parse error";
}  // namespace

JSONRefErrorLogger::JSONRefErrorLogger(const JSONRefObject& obj, std::string&& in_err_str)
    : ::GfxDriver::RenderErrorLogger(enable_logging)
    , ctx(&obj.getQueryRendererContext())
    , json_path(obj.getJsonPathRef())
    , err_str(std::move(in_err_str)) {}

JSONRefErrorLogger::JSONRefErrorLogger(const JSONLocation& loc, std::string&& in_err_str)
    : ::GfxDriver::RenderErrorLogger(enable_logging)
    , ctx(loc.getCtx())
    , json_path(loc.getPathRef())
    , err_str(std::move(in_err_str)) {}

JSONRefErrorLogger::JSONRefErrorLogger(const QueryRendererContext* const in_ctx,
                                       const rapidjson::Pointer& in_json_path,
                                       std::string&& in_err_str)
    : ::GfxDriver::RenderErrorLogger(enable_logging)
    , ctx(in_ctx)
    , json_path(in_json_path)
    , err_str(std::move(in_err_str)) {}

std::string JSONRefErrorLogger::getLogMsg() const {
  auto exc_msg = getExceptionMsg();
  return (ctx ? std::string(ctx->getRenderSession()) + ", " + exc_msg : exc_msg);
};

std::string JSONRefErrorLogger::getExceptionMsg() const {
  return std::string(json_err_str_prefix) + " (" +
         RapidJSONUtils::getPointerPath(json_path) + "): " + err_str;
}

}  // namespace QueryRenderer
