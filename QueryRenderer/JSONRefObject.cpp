#include "JSONRefObject.h"

namespace QueryRenderer {

rapidjson::Value JSONRefObject::toJSON(
    rapidjson::Document::AllocatorType* allocator) const {
  std::unique_ptr<rapidjson::Document> d;
  if (!allocator) {
    d = std::make_unique<rapidjson::Document>();
    allocator = &d->GetAllocator();
  }
  rapidjson::Value obj(rapidjson::kObjectType);
  rapidjson::Value namev(_name.c_str(), _name.length(), *allocator);
  obj.AddMember("name", namev, *allocator);
  _toJSONInternal(obj, *allocator);
  return obj;
}

std::string to_string(const RefType refType) {
  switch (refType) {
    case RefType::DATA:
      return "DATA";
    case RefType::SCALE:
      return "SCALE";
    default:
      return "UNKNOWN";
  }

  return "";
}

std::string to_string(const RefEventType refEventType) {
  switch (refEventType) {
    case RefEventType::UPDATE:
      return "UPDATE";
    case RefEventType::REMOVE:
      return "REMOVE";
    case RefEventType::REPLACE:
      return "REPLACE";
    case RefEventType::ALL:
      return "ALL";
  }

  return "";
}

}  // namespace QueryRenderer

std::ostream& operator<<(std::ostream& os, const QueryRenderer::RefType refType) {
  os << QueryRenderer::to_string(refType);
  return os;
}

std::ostream& operator<<(std::ostream& os,
                         const QueryRenderer::RefEventType refEventType) {
  os << QueryRenderer::to_string(refEventType);
  return os;
}
