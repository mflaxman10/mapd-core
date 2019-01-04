#include "JSONRefErrorLogger.h"
#include "../JSONRefObject.h"
#include "../QueryRendererContext.h"
#include "RapidJSONUtils.h"

namespace QueryRenderer {

namespace {
constexpr bool enable_logging = true;
}  // namespace

JSONRefErrorLogger::JSONRefErrorLogger(const JSONRefObject& obj, std::string&& in_err_str)
    : ::GfxDriver::RenderErrorLogger(enable_logging)
    , json_path(obj.getJsonPathRef())
    , ctx(&obj.getQueryRendererContext())
    , err_str(std::move(in_err_str)) {}

std::string JSONRefErrorLogger::getLogMsg() const {
  auto exc_msg = getExceptionMsg();
  return (ctx ? std::string(ctx->getRenderSession()) + ", " + exc_msg : exc_msg);
};

std::string JSONRefErrorLogger::getExceptionMsg() const {
  return RapidJSONUtils::getPointerPath(json_path) + ": " + err_str;
}

}  // namespace QueryRenderer
