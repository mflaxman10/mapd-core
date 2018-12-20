#ifndef QUERYRENDERER_RAPIDJSONUTILS_H_
#define QUERYRENDERER_RAPIDJSONUTILS_H_

#include "../Marks/Enums.h"
#include "../RenderSession.h"
#include "AnyDataType.h"

#include <GfxDriver/Colors/ColorUnion.h>
#include <GfxDriver/Colors/Types.h>
#include <GfxDriver/RenderError.h>

#include <rapidjson/document.h>
#include <rapidjson/pointer.h>
#include <rapidjson/writer.h>
#include <memory>
#include <string>

namespace QueryRenderer {

struct RapidJSONUtils {
  inline static std::string getNullStr() { return "NULL"; }
  typedef std::unique_ptr<rapidjson::Value> JsonCacheUqPtr;

  static std::string getPointerPath(const rapidjson::Pointer& ptr);

  static std::string getObjAsString(const rapidjson::Value& obj);

  static const std::string jsonErrorStrPrefix;
  static std::string getJsonParseErrorStr(const std::string& errStr);
  static std::string getJsonParseErrorStr(const rapidjson::Value& obj,
                                          const std::string& errStr);
  static std::string getJsonParseErrorStr(const RenderSession& render_session,
                                          const std::string& errStr);
  static std::string getJsonParseErrorStr(const RenderSession& render_session,
                                          const rapidjson::Value& obj,
                                          const std::string& errStr);

  static QueryDataType getDataTypeFromJSONObj(const rapidjson::Value& obj,
                                              bool supportString = false);
  static AnyDataType getAnyDataFromJSONObj(const rapidjson::Value& obj,
                                           bool supportString = false);
  static QueryDataType getHigherPriorityDataType(const AnyDataType& baseDataType,
                                                 const AnyDataType& checkDataType);
  static QueryDataType getHigherPriorityDataType(const QueryDataType baseDataType,
                                                 const QueryDataType checkDataType);

  template <typename T>
  static T getNumValFromJSONObj(const rapidjson::Value& obj) {
    RUNTIME_EX_ASSERT(obj.IsNumber() || obj.IsBool() || obj.IsString(),
                      getJsonParseErrorStr(obj,
                                           "getNumValFromJSONObj(): rapidjson object is "
                                           "not a number. Cannot get a number value."));

    T rtn(0);

    // TODO: do min/max checks?
    // How would we do this? implicit conversions apparently
    // take place in >=< operations and therefore
    // min/max checks here wouldn't work. For now, implicitly
    // coverting between possible types, but it could result
    // in undefined/unexpected behavior.
    // One way is to have a template specialization for
    // each basic type. Might be the only way to fix.
    // T max = std::numeric_limits<T>::max();
    // T min = std::numeric_limits<T>::lowest();

    if (obj.IsBool()) {
      auto val = obj.GetBool();
      rtn = static_cast<T>(val);
    } else if (obj.IsInt()) {
      auto val = obj.GetInt();
      rtn = static_cast<T>(val);
    } else if (obj.IsUint()) {
      auto val = obj.GetUint();
      rtn = static_cast<T>(val);
    } else if (obj.IsInt64()) {
      auto val = obj.GetInt64();
      rtn = static_cast<T>(val);
    } else if (obj.IsUint64()) {
      auto val = obj.GetUint64();
      rtn = static_cast<T>(val);
    } else if (obj.IsDouble()) {
      auto val = obj.GetDouble();
      rtn = static_cast<T>(val);
    } else if (obj.IsString()) {
      // TODO(croot): this would only be called in int/uint cases.
      // could make specialized funcs to thin out the other types
      auto val = obj.GetString();
      auto enumVal = convertStringToSymbolShapeEnum(val);
      RUNTIME_EX_ASSERT(
          enumVal >= 0,
          getJsonParseErrorStr(obj, "json object is not a valid symbol shape"));
      return static_cast<T>(enumVal);
    }

    return rtn;
  }

  template <typename T,
            typename std::enable_if<std::is_arithmetic<T>::value>::type* = nullptr>
  static rapidjson::Value valToJSON(const T val,
                                    rapidjson::Document::AllocatorType& allocator) {
    if (val == getNullValue<T>()) {
      return valToJSON(getNullStr(), allocator);
    }
    return rapidjson::Value(val);
  }

  static rapidjson::Value valToJSON(const std::string& val,
                                    rapidjson::Document::AllocatorType& allocator);

  template <
      class T,
      typename std::enable_if<std::integral_constant<
          bool,
          ::GfxDriver::Colors::is_color<T>::value ||
              ::GfxDriver::Colors::is_color_union<T>::value>::value>::type* = nullptr>
  static rapidjson::Value valToJSON(const T& val,
                                    rapidjson::Document::AllocatorType& allocator) {
    return valToJSON(std::string(val), allocator);
  }

  static rapidjson::Value valToJSON(const AnyDataType& val,
                                    rapidjson::Document::AllocatorType& allocator);
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_RAPIDJSONUTILS_H_
