#ifndef QUERYRENDERER_RAPIDJSONUTILS_H_
#define QUERYRENDERER_RAPIDJSONUTILS_H_

#include "../Interface/RenderSession.h"
#include "../Marks/Enums.h"
#include "AnyDataType.h"
#include "JSONRefErrorLogger.h"

#include <GfxDriver/Colors/ColorUnion.h>
#include <GfxDriver/Colors/Types.h>
#include <GfxDriver/RenderError.h>

#include <rapidjson/document.h>
#include <rapidjson/pointer.h>
#include <rapidjson/writer.h>
#include <memory>
#include <string>

namespace QueryRenderer {

enum class JSONValueType {
  kBool,
  kNumber,
  kUInt,
  kInt,
  kUInt64,
  kInt64,
  kDouble,
  kString,
  kObject,
  kArray
};

class JSONLocation {
 public:
  static inline std::string getPointerPath(const rapidjson::Pointer& ptr) {
    rapidjson::StringBuffer sb;
    ptr.Stringify(sb);
    return sb.GetString();
  }

  JSONLocation() : session(nullptr), value(nullptr), path() {}
  explicit JSONLocation(const RenderSession& in_session,
                        const rapidjson::Value* const in_value,
                        const rapidjson::Pointer& in_path)
      : session(&in_session), value(in_value), path(in_path) {}
  JSONLocation(const JSONLocation& other)
      : session(other.session), value(other.value), path(other.path) {}
  JSONLocation(JSONLocation&& other)
      : session(std::move(other.session))
      , value(std::move(other.value))
      , path(std::move(other.path)) {}

  JSONLocation& operator=(const JSONLocation& other) {
    session = other.session;
    value = other.value;
    path = other.path;
    return *this;
  }

  JSONLocation& operator=(JSONLocation&& other) {
    session = std::move(other.session);
    value = std::move(other.value);
    path = std::move(other.path);
    return *this;
  }

  inline bool isValid() const { return value != nullptr; }
  inline bool isBool() const { return value ? value->IsBool() : false; }
  inline bool isNumber() const { return value ? value->IsNumber() : false; }
  inline bool isUint() const { return value ? value->IsUint() : false; }
  inline bool isInt() const { return value ? value->IsInt() : false; }
  inline bool isUint64() const { return value ? value->IsUint64() : false; }
  inline bool isInt64() const { return value ? value->IsInt64() : false; }
  inline bool isDouble() const { return value ? value->IsDouble() : false; }
  inline bool isString() const { return value ? value->IsString() : false; }
  inline bool isObject() const { return value ? value->IsObject() : false; }
  inline bool isArray() const { return value ? value->IsArray() : false; }

  inline bool isType(const JSONValueType type) const {
    using vt = JSONValueType;
    switch (type) {
      case vt::kBool:
        return value ? value->IsBool() : false;
      case vt::kNumber:
        return value ? value->IsNumber() : false;
      case vt::kUInt:
        return value ? value->IsUint() : false;
      case vt::kInt:
        return value ? value->IsInt() : false;
      case vt::kUInt64:
        return value ? value->IsUint64() : false;
      case vt::kInt64:
        return value ? value->IsInt64() : false;
      case vt::kDouble:
        return value ? value->IsDouble() : false;
      case vt::kString:
        return value ? value->IsString() : false;
      case vt::kObject:
        return value ? value->IsObject() : false;
      case vt::kArray:
        return value ? value->IsArray() : false;
    }
    return false;
  }

  inline bool getBool() const {
    CHECK(value) << getPointerPath(path);
    return value->GetBool();
  }
  inline int32_t getInt() const {
    CHECK(value) << getPointerPath(path);
    return value->GetInt();
  }
  inline uint32_t getUint() const {
    CHECK(value) << getPointerPath(path);
    return value->GetUint();
  }
  inline int64_t getInt64() const {
    CHECK(value) << getPointerPath(path);
    return value->GetInt64();
  }
  inline uint64_t getUint64() const {
    CHECK(value) << getPointerPath(path);
    return value->GetUint64();
  }
  inline double getDouble() const {
    CHECK(value) << getPointerPath(path);
    return value->GetDouble();
  }

  inline std::string getString() const {
    CHECK(value) << getPointerPath(path);
    return value->GetString();
  }

  JSONLocation operator[](const size_t i) const;
  JSONLocation operator[](const std::string& key) const;

  bool hasMember(const std::string& key) const;
  JSONLocation getMember(const std::string& key) const;
  JSONLocation getMember(const std::string& key,
                         const JSONValueType expectsType,
                         const bool isRequired) const;
  JSONLocation getArrayMember(const size_t i, const JSONValueType expectsType) const;

  std::vector<std::string> getMemberNames() const;

  size_t size() const { return (value ? value->Size() : 0); }

  inline const RenderSession& getRenderSessionRef() const {
    CHECK(session);
    return *session;
  }
  inline const rapidjson::Value& getValueRef() const {
    CHECK(value) << getPointerPath(path);
    return *value;
  }

  inline const rapidjson::Pointer& getPathRef() const { return path; }

 private:
  const RenderSession* session;
  const rapidjson::Value* value;
  rapidjson::Pointer path;
};

struct RapidJSONUtils {
  inline static std::string getNullStr() { return "NULL"; }
  using JsonCacheUqPtr = std::unique_ptr<rapidjson::Value>;
  static inline std::string getPointerPath(const rapidjson::Pointer& ptr) {
    return JSONLocation::getPointerPath(ptr);
  }

  static inline bool isValidPath(const rapidjson::Pointer& ptr) {
    return ptr.GetTokenCount() > 0;
  }

  static std::string getObjAsString(const rapidjson::Value& obj);

  static JSONRefErrorLogger createJsonParseError(const JSONLocation& objLoc,
                                                 std::string&& errStr);
  static JSONRefErrorLogger createJsonParseError(const RenderSession& renderSession,
                                                 const rapidjson::Pointer& objPath,
                                                 std::string&& errStr);

  static QueryDataType getDataTypeFromJSONObj(const JSONLocation& obj_loc,
                                              bool supportString = false);
  static AnyDataType getAnyDataFromJSONObj(const JSONLocation& obj_loc,
                                           bool supportString = false);
  static QueryDataType getHigherPriorityDataType(const AnyDataType& baseDataType,
                                                 const AnyDataType& checkDataType);
  static QueryDataType getHigherPriorityDataType(const QueryDataType baseDataType,
                                                 const QueryDataType checkDataType);

  template <typename T>
  static T getNumValFromJSONObj(const JSONLocation& obj_loc) {
    RUNTIME_EX_ASSERT(obj_loc.isNumber() || obj_loc.isBool() || obj_loc.isString(),
                      createJsonParseError(obj_loc,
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

    const auto& obj = obj_loc.getValueRef();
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
          createJsonParseError(obj_loc, "json object is not a valid symbol shape"));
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

  template <class T,
            typename std::enable_if<std::integral_constant<
                bool,
                ::GfxDriver::is_color<T>::value ||
                    ::GfxDriver::is_color_union<T>::value>::value>::type* = nullptr>
  static rapidjson::Value valToJSON(const T& val,
                                    rapidjson::Document::AllocatorType& allocator) {
    return valToJSON(std::string(val), allocator);
  }

  static rapidjson::Value valToJSON(const AnyDataType& val,
                                    rapidjson::Document::AllocatorType& allocator);
};

}  // namespace QueryRenderer

#endif  // QUERYRENDERER_RAPIDJSONUTILS_H_
