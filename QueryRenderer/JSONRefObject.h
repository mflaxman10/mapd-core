#ifndef QUERYRENDERER_JSONREFOBJECT_H_
#define QUERYRENDERER_JSONREFOBJECT_H_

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
  void evalToJSON(rapidjson::Writer<rapidjson::StringBuffer>& writer) const {
    writer.StartObject();
    writer.Key("name");
    writer.String(_name.c_str());
    _evalToJSONInternal(writer);
    writer.EndObject();
  }

 protected:
  JSONRefObject(const RefType refType,
                const std::string& name,
                const rapidjson::Pointer& jsonPath)
      : _name(name), _jsonPath(jsonPath), _refType(refType) {}

  std::string _name;
  rapidjson::Pointer _jsonPath;

 private:
  RefType _refType;

  virtual void _evalToJSONInternal(
      rapidjson::Writer<rapidjson::StringBuffer>& writer) const = 0;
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
