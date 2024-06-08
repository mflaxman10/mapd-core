#include "GfxDriver/Commands/QueryPool.h"

namespace gfx {

QueryPool::QueryPool(const DeviceContext& device_context,
                     std::string_view resource_tracking_string)
    : Resource(device_context, resource_tracking_string, ResourceType::kQueryPool) {}

std::string to_string(const gfx::QueryPool::Type type) {
  using e = gfx::QueryPool::Type;
  switch (type) {
    case e::kTimestamp:
      return "kTimestamp";
  }
  return "";
}

std::string to_string(const gfx::QueryPool::GetResultMode option) {
  using e = gfx::QueryPool::GetResultMode;
  switch (option) {
    case e::kNone:
      return "None";
    case e::kWait:
      return "Wait";
    case e::kWithAvailability:
      return "WithAvailability";
  }
  return "";
}

}  // end namespace gfx

std::ostream& operator<<(std::ostream& os, const gfx::QueryPool::Type& type) {
  using e = gfx::QueryPool::Type;
  switch (type) {
    case e::kTimestamp:
      os << "Timestamp";
      break;
  }
  return os;
}

std::ostream& operator<<(std::ostream& os, const gfx::QueryPool::GetResultMode& option) {
  using e = gfx::QueryPool::GetResultMode;
  switch (option) {
    case e::kNone:
      os << "None";
      break;
    case e::kWait:
      os << "Wait";
      break;
    case e::kWithAvailability:
      os << "WithAvailability";
      break;
  }
  return os;
}
