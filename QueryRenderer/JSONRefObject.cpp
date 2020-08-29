#include "QueryRenderer/JSONRefObject.h"

namespace QueryRenderer {

rapidjson::Value JSONRefObject::toJSON(
    rapidjson::Document::AllocatorType* allocator) const {
  std::unique_ptr<rapidjson::Document> d;
  if (!allocator) {
    d = std::make_unique<rapidjson::Document>();
    allocator = &d->GetAllocator();
  }
  rapidjson::Value obj(rapidjson::kObjectType);
  rapidjson::Value namev(name_.c_str(), name_.length(), *allocator);
  obj.AddMember("name", namev, *allocator);
  toJSONInternal(obj, *allocator);
  return obj;
}

std::string to_string(const RefType ref_type) {
  switch (ref_type) {
    case RefType::kData:
      return "DATA";
    case RefType::kScale:
      return "SCALE";
    case RefType::kProjection:
      return "PROJECTION";
  }
  UNREACHABLE();
  return "";
}

std::string to_string(const RefEventType ref_event_type) {
  switch (ref_event_type) {
    case RefEventType::kUpdate:
      return "UPDATE";
    case RefEventType::kRemove:
      return "REMOVE";
    case RefEventType::kReplace:
      return "REPLACE";
    case RefEventType::kAll:
      return "ALL";
  }
  UNREACHABLE();
  return "";
}

}  // namespace QueryRenderer

std::ostream& operator<<(std::ostream& os, const QueryRenderer::RefType ref_type) {
  os << QueryRenderer::to_string(ref_type);
  return os;
}

std::ostream& operator<<(std::ostream& os,
                         const QueryRenderer::RefEventType ref_event_type) {
  os << QueryRenderer::to_string(ref_event_type);
  return os;
}
