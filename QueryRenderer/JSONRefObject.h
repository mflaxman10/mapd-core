#ifndef QUERYRENDERER_JSONREFOBJECT_H_
#define QUERYRENDERER_JSONREFOBJECT_H_

#include "QueryRenderer/Utils/RapidJSONUtils.h"
#include "Types.h"
#include "Utils/JSONRefErrorLogger.h"

#include <rapidjson/pointer.h>
#include <rapidjson/writer.h>
#include <functional>
#include <memory>

namespace QueryRenderer {

enum class RefType { DATA = 0, PROJECTION, SCALE };
class JSONRefObject {
 public:
  virtual ~JSONRefObject() {}

  RefType getRefType() const { return _refType; }
  std::string getName() const { return _name; }
  const std::string& getNameRef() const { return _name; }
  const rapidjson::Pointer& getJsonPathRef() const { return _jsonPath; }
  const QueryRendererContext& getQueryRendererContext() const {
    CHECK(_ctx);
    return *_ctx;
  }

  rapidjson::Value toJSON(rapidjson::Document::AllocatorType* allocator = nullptr) const;

 protected:
  JSONRefObject(const QueryRendererContextShPtr& ctx,
                const RefType refType,
                const std::string& name,
                const rapidjson::Pointer& jsonPath)
      : _ctx(ctx), _name(name), _jsonPath(jsonPath), _refType(refType) {}

  inline JSONRefErrorLogger createJSONRefError(std::string&& err_str) const {
    return JSONRefErrorLogger(*this, std::move(err_str));
  }

  QueryRendererContextShPtr _ctx;
  std::string _name;
  rapidjson::Pointer _jsonPath;

 private:
  RefType _refType;

  virtual void _toJSONInternal(rapidjson::Value& obj,
                               rapidjson::Document::AllocatorType& allocator) const = 0;
};
using RefObjWkPtr = std::shared_ptr<JSONRefObject>;
using RefObjShPtr = std::shared_ptr<JSONRefObject>;

enum class RefEventType { UPDATE = 0, REMOVE, REPLACE, ALL };
using RefEventCallback = std::function<void(RefEventType, const RefObjShPtr&)>;
using RefCallbackId = uint32_t;
using PropUpdateCallbackId = uint32_t;

std::string to_string(const RefEventType refEventType);
std::string to_string(const RefType refType);
std::string to_string(const RefEventType refEventType);

}  // namespace QueryRenderer

std::ostream& operator<<(std::ostream& os,
                         const QueryRenderer::RefEventType refEventType);
std::ostream& operator<<(std::ostream& os, const QueryRenderer::RefType refType);
std::ostream& operator<<(std::ostream& os, const QueryRenderer::RefEventType refType);

#endif  // QUERYRENDERER_JSONREFOBJECT_H_
