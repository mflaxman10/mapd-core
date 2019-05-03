#include <QueryRenderer/ResourceTracking.h>

namespace QueryRenderer {

std::string ResourceTrackingString(const std::string& resourceCreator,
                                   const int resourceIndex) {
  // placeholder for now
  // we need to get the SessionID into this
  std::string resource_tracking_string = resourceCreator;
  if (resourceIndex >= 0) {
    resource_tracking_string += "[" + std::to_string(resourceIndex) + "]";
  }
  return resource_tracking_string;
}

}  // namespace QueryRenderer